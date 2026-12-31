#include "swbfo/core/quest.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <format>
#include <numbers>
#include <sstream>
#include <stdexcept>

#include "swbfo/core/hub_edit.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"
#include "swbfo/core/loadout.h"
#include "swbfo/core/wildlife.h"

namespace swbfo::core {
namespace {

bool same_ci(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](char x, char y) { return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y)); });
}

std::string trim(std::string s) {
    const auto not_space = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
    s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
    return s;
}

std::vector<std::string> split_list(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    std::string part;
    while (std::getline(in, part, ',')) {
        part = trim(part);
        if (!part.empty()) {
            out.push_back(part);
        }
    }
    return out;
}

// Galaxies "x z" (and an optional radius) to game space.
bool galaxies_point(const std::string& text, Vec3& out, double* radius = nullptr) {
    std::istringstream in(text);
    double x = 0, z = 0;
    if (!(in >> x >> z)) {
        return false;
    }
    out = {-x, 0, z};
    double r = 0;
    if (radius != nullptr && (in >> r)) {
        *radius = r;
    }
    return true;
}

double flat_distance(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.z - b.z);
}

// From `p` to the nearest point of the way from `a` to `b`, across.
double flat_distance_to_way(Vec3 p, Vec3 a, Vec3 b) {
    const double dx = b.x - a.x, dz = b.z - a.z;
    const double length2 = dx * dx + dz * dz;
    const double t = length2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / length2, 0.0, 1.0) : 0.0;
    return std::hypot(p.x - (a.x + dx * t), p.z - (a.z + dz * t));
}

// "type count [waves]" (QuestAmbush); false if it isn't.
bool parse_ambush(const std::string& text, QuestAmbush& out) {
    std::istringstream in(text);
    QuestAmbush a;
    if (!(in >> a.type >> a.count) || a.count <= 0) return false;
    if (!(in >> a.waves)) a.waves = 1;
    a.count = std::min(a.count, 30);
    a.waves = std::clamp(a.waves, 1, 10);
    out = a;
    return true;
}

// "2 min 30 s", "45 s".
std::string say_seconds(double seconds) {
    const int s = int(std::lround(std::max(0.0, seconds)));
    if (s < 60) return std::format("{} s", s);
    return s % 60 == 0 ? std::format("{} min", s / 60) : std::format("{} min {} s", s / 60, s % 60);
}

uint64_t mix(uint64_t z) {
    z += 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

std::string plural(const std::string& name) {
    if (name.empty() || name.back() == 's') {
        return name;
    }
    return name + "s";
}

bool inside(const QuestStep& step, Vec3 at) {
    return !step.where || flat_distance(*step.where, at) <= step.radius;
}

QuestProgress* find_progress(std::vector<QuestProgress>& journal, std::string_view id) {
    for (QuestProgress& p : journal) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

const QuestProgress* find_progress(const std::vector<QuestProgress>& journal, std::string_view id) {
    for (const QuestProgress& p : journal) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

} // namespace

int quest_open_level(const QuestDef& def) {
    if (!def.calls.empty() || def.calls_any.first > 0 || !def.collection.empty() || !def.slot_of.empty()) return 1;
    return std::max(1, def.level - quest_level_reach);
}

bool quest_level_met(const QuestDef& def, int level) {
    return level <= 0 || level >= quest_open_level(def);
}

bool target_matches(std::string_view target, const KillTags& tags) {
    if (target.empty()) {
        return false;
    }
    // A lair's den is no creature: only a step naming it (or any lair) counts it.
    if (tags.lair) return same_ci(target, "lair") || same_ci(target, tags.type_id);
    if (same_ci(tags.type_id, quest_citizens)) return same_ci(target, quest_citizens);  // (never a kill's)
    if (same_ci(target, "any")) return true;
    if (same_ci(target, "creature")) return !tags.bandit;
    if (same_ci(target, "bandit")) return tags.bandit;
    return same_ci(target, tags.type_id) || (!tags.gang.empty() && same_ci(target, tags.gang));
}

const std::string& quest_step_prey(const QuestStep& step) {
    static const std::string none;
    switch (step.kind) {
    case QuestStepKind::kill: return step.target.starts_with("lair") ? none : step.target;
    case QuestStepKind::apply: return step.defeats ? step.on : none;
    case QuestStepKind::collect: return !step.drop_from.empty() ? step.drop_from : step.track;
    case QuestStepKind::use: return step.drop_from;
    default: return none;
    }
}

int quest_step_foes(const QuestStep& step) {
    if (quest_step_prey(step).empty()) return 0;
    if (step.kind != QuestStepKind::use) return step.count;
    int n = 0;
    for (const auto& [item, count] : step.spot_needs) n += item.empty() ? 0 : count;
    return n;
}

std::optional<QuestStepKind> quest_step_kind_from_name(std::string_view name) {
    if (same_ci(name, "go_to") || same_ci(name, "goto")) return QuestStepKind::go_to;
    if (same_ci(name, "kill")) return QuestStepKind::kill;
    if (same_ci(name, "collect")) return QuestStepKind::collect;
    if (same_ci(name, "talk_to") || same_ci(name, "talk")) return QuestStepKind::talk_to;
    if (same_ci(name, "deliver")) return QuestStepKind::deliver;
    if (same_ci(name, "event") || same_ci(name, "do")) return QuestStepKind::event;
    if (same_ci(name, "use")) return QuestStepKind::use;
    if (same_ci(name, "battle")) return QuestStepKind::battle;
    if (same_ci(name, "race")) return QuestStepKind::race;
    if (same_ci(name, "apply") || same_ci(name, "use_item")) return QuestStepKind::apply;
    if (same_ci(name, "escort")) return QuestStepKind::escort;
    if (same_ci(name, "quest")) return QuestStepKind::quest;
    if (same_ci(name, "emote")) return QuestStepKind::emote;
    return std::nullopt;
}

std::string_view quest_step_kind_name(QuestStepKind kind) {
    switch (kind) {
    case QuestStepKind::go_to: return "go_to";
    case QuestStepKind::kill: return "kill";
    case QuestStepKind::collect: return "collect";
    case QuestStepKind::talk_to: return "talk_to";
    case QuestStepKind::deliver: return "deliver";
    case QuestStepKind::event: return "event";
    case QuestStepKind::use: return "use";
    case QuestStepKind::battle: return "battle";
    case QuestStepKind::race: return "race";
    case QuestStepKind::apply: return "apply";
    case QuestStepKind::escort: return "escort";
    case QuestStepKind::quest: return "quest";
    case QuestStepKind::emote: return "emote";
    }
    return "go_to";
}

std::string describe_direction(Vec3 from, Vec3 to) {
    const double east = -(to.x - from.x);
    const double north = to.z - from.z;
    const double distance = std::hypot(east, north);
    static constexpr const char* names[] = {"north", "north-east", "east", "south-east",
                                            "south", "south-west", "west", "north-west"};
    double bearing = std::atan2(east, north) * 180 / std::numbers::pi;  // 0 north, 90 east
    if (bearing < 0) bearing += 360;
    const char* direction = names[int(std::lround(bearing / 45)) % 8];
    if (distance < 1000) {
        return std::format("{} m {}", int(std::lround(distance / 10) * 10), direction);
    }
    return std::format("{:.1f} km {}", distance / 1000, direction);
}

std::string normalize_planet(std::string_view name) {
    std::string out;
    for (const char c : name) {
        if (std::isalnum(uint8_t(c))) out.push_back(char(std::tolower(uint8_t(c))));
    }
    return out;
}

std::optional<QuestStanding> parse_quest_standing(std::string_view text) {
    std::istringstream in{std::string(text)};
    std::string who, level, extra;
    if (!(in >> who >> level) || (in >> extra)) return std::nullopt;
    QuestStanding out;
    const std::string faction = normalize_faction(who);
    if (std::find(playable_factions.begin(), playable_factions.end(), faction) != playable_factions.end()) {
        out.key = faction;
    } else if (who.find(':') != std::string::npos) {
        out.key = who;
    } else {
        out.key = group_reputation_key(who);
    }
    for (char& c : out.key) c = char(std::tolower(uint8_t(c)));
    if (const auto tier = reputation_tier_from_name(level)) {
        out.amount = reputation_threshold(*tier);
        return out;
    }
    try {
        size_t used = 0;
        out.amount = std::stoll(level, &used);
        if (used != level.size()) return std::nullopt;
    } catch (const std::exception&) {
        return std::nullopt;
    }
    return out;
}

void QuestBook::set_planet(std::string_view planet) {
    planet_ = normalize_planet(planet);
}

bool QuestBook::local(const QuestDef& def) const {
    return planet_.empty() || def.planet.empty() || def.planet == planet_;
}

bool QuestBook::here(const QuestStep& step) const {
    // Aboard an instance: only there (its planet is its giver's). A book on
    // no planet (one planet only) takes every step as here.
    if (!step.aboard.empty() && !(planet_.empty() && instance_.empty())) return same_ci(step.aboard, instance_);
    return planet_.empty() || step.planet.empty() || step.planet == planet_;
}

std::string QuestBook::place_name(std::string_view place) const {
    if (const auto it = place_names_.find(normalize_planet(place)); it != place_names_.end()) return it->second;
    std::string shown(place);
    if (!shown.empty()) shown[0] = char(std::toupper(static_cast<unsigned char>(shown[0])));
    const size_t digits = shown.find_last_not_of("0123456789");
    if (digits != std::string::npos && digits + 1 < shown.size() && shown[digits] != ' ' && shown[digits] != '_') {
        shown.insert(digits + 1, " ");  // "yavin4" -> "Yavin 4"
    }
    return shown;
}

std::string QuestBook::where_name(const QuestStep& step) const {
    return place_name(step.aboard.empty() ? step.planet : step.aboard);
}

void QuestBook::load(const std::filesystem::path& path) {
    if (std::filesystem::is_directory(path)) {
        std::vector<std::filesystem::path> files;
        for (const auto& entry : std::filesystem::directory_iterator(path)) {
            if (entry.is_regular_file() && entry.path().extension() == ".ini") files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        for (const auto& file : files) load(file);
        return;
    }
    const Ini ini = Ini::load(path);
    const std::string where = path.string();
    const size_t first = quests_.size();  // this file's quests start here
    QuestDef* current = nullptr;
    for (const Ini::Section& s : ini.sections()) {
        if (s.name == "quest") {
            QuestDef def;
            def.id = s.get("Id").value_or("");
            if (def.id.empty() || def.id.starts_with("mission:")) {
                throw std::runtime_error(where + ": a [quest] needs an Id (not mission:...)");
            }
            def.title = s.get("Title").value_or(def.id);
            def.giver = s.get("Giver").value_or("");
            def.summary = s.get("Summary").value_or("");
            def.done_text = s.get("Done").value_or("");
            def.done_from = s.get("DoneFrom").value_or("");
            def.repeatable = s.number("Repeatable", 0) != 0;
            def.start = same_ci(trim(s.get("NewCharacter").value_or("no")), "yes");
            def.cooldown_hours = std::max(0.0, s.number("Cooldown", 0));
            if (def.cooldown_hours > 0 && !def.repeatable) {
                throw std::runtime_error(where + ": " + def.id + ": a Cooldown is for a Repeatable quest");
            }
            def.park = s.get("Park").value_or("");
            for (char& c : def.park) c = char(std::tolower(uint8_t(c)));
            def.level = std::clamp(int(s.number("Level", 1)), 1, 100);
            def.planet = normalize_planet(s.get("Planet").value_or(""));
            def.line = s.get("Line").value_or("");
            for (char& c : def.line) c = char(std::tolower(uint8_t(c)));
            if (!def.line.empty() && def.line != "legacy" && def.line != "starter") {
                throw std::runtime_error(where + ": " + def.id + ": Line is legacy or starter");
            }
            def.badge = s.get("Badge").value_or("");
            def.collection = s.get("Collection").value_or("");
            if (!def.collection.empty()) {
                if (!def.giver.empty() || def.repeatable || !def.next.empty()) {
                    throw std::runtime_error(where + ": " + def.id + ": a Collection has no Giver and isn't Repeatable");
                }
                def.line = "collection";
            }
            for (const auto& [key, value] : s.values) {
                if (same_ci(key, "Requires")) {
                    for (std::string& id : split_list(value)) def.prerequisites.push_back(std::move(id));
                } else if (same_ci(key, "Standing")) {
                    const auto standing = parse_quest_standing(value);
                    if (!standing) {
                        throw std::runtime_error(where + ": " + def.id + ": bad Standing '" + value +
                                                 "' (who and a tier or amount: jabba honored)");
                    }
                    def.standing.push_back(*standing);
                } else if (same_ci(key, "RequiresAny")) {
                    // Quest ids, or standings ("jabba honored": they have a space).
                    for (std::string& alt : split_list(value)) {
                        if (alt.find(' ') == std::string::npos) {
                            def.any_quests.push_back(std::move(alt));
                        } else if (const auto standing = parse_quest_standing(alt)) {
                            def.any_standing.push_back(*standing);
                        } else {
                            throw std::runtime_error(where + ": " + def.id + ": bad RequiresAny standing '" + alt + "'");
                        }
                    }
                } else if (same_ci(key, "Buff")) {
                    parse_stat_modifier(trim(value), where + ": " + def.id);  // (throws if it isn't one)
                    def.reward.buff.push_back(trim(value));
                } else if (same_ci(key, "PiecesFrom")) {
                    for (std::string& name : split_list(value)) def.pieces_from.push_back(std::move(name));
                } else if (same_ci(key, "Excludes")) {
                    for (std::string& id : split_list(value)) def.excludes.push_back(std::move(id));
                } else if (same_ci(key, "Unless")) {
                    for (std::string& id : split_list(value)) def.unless.push_back(std::move(id));
                } else if (same_ci(key, "Next")) {
                    for (std::string& id : split_list(value)) def.next.push_back(std::move(id));
                } else if (same_ci(key, "CallsAt") && same_ci(trim(value).substr(0, 4), "any ")) {
                    std::istringstream in(trim(value).substr(4));
                    std::string at, extra;
                    int count = 0, level = 0;
                    if (!(in >> count >> at >> level) || (in >> extra) || !same_ci(at, "at") || count < 1 ||
                        level < 1 || level > 100) {
                        throw std::runtime_error(where + ": " + def.id + ": bad CallsAt '" + trim(value) +
                                                 "' (any so many at a level: any 2 at 100)");
                    }
                    def.calls_any = {count, level};
                } else if (same_ci(key, "CallsAt")) {
                    for (const std::string& part : split_list(value)) {
                        std::istringstream in(part);
                        std::string profession, extra;
                        int level = 0;
                        if (!(in >> profession >> level) || (in >> extra) || level < 1 || level > 100) {
                            throw std::runtime_error(where + ": " + def.id + ": bad CallsAt '" + part +
                                                     "' (a profession and a level: melee 100)");
                        }
                        def.calls.emplace_back(profession, level);
                    }
                } else if (same_ci(key, "Item")) {
                    def.reward.items.push_back(trim(value));
                } else if (same_ci(key, "Choice")) {
                    def.reward.choices.push_back(trim(value));
                } else if (same_ci(key, "Grant")) {
                    def.grants.push_back(trim(value));
                } else if (same_ci(key, "ClearsZone")) {
                    std::istringstream in(trim(value));
                    double minutes = 0;
                    std::string name;
                    if (!(in >> minutes) || minutes <= 0 || !std::getline(in >> std::ws, name) || name.empty()) {
                        throw std::runtime_error(where + ": " + def.id + ": ClearsZone = <minutes> <zone name>");
                    }
                    def.reward.clears_zone = name;
                    def.reward.clears_minutes = minutes;
                } else if (same_ci(key, "Resets")) {
                    std::string park = trim(value);
                    for (char& c : park) c = char(std::tolower(uint8_t(c)));
                    def.reward.resets.push_back(std::move(park));
                } else if (same_ci(key, "Reputation") || same_ci(key, "Rank")) {
                    // "<group> <amount>" / "<group> <rank name>"
                    const std::string text = trim(value);
                    const size_t space = text.find(' ');
                    if (space == std::string::npos) {
                        throw std::runtime_error(where + ": " + def.id + ": " + key + " needs a group and " +
                                                 (same_ci(key, "Rank") ? "a rank" : "an amount"));
                    }
                    const std::string group = text.substr(0, space);
                    const std::string rest = trim(text.substr(space + 1));
                    if (same_ci(key, "Rank")) {
                        def.reward.ranks.emplace_back(group, rest);
                    } else {
                        try {
                            def.reward.reputation.emplace_back(group, std::stoll(rest));
                        } catch (const std::exception&) {
                            throw std::runtime_error(where + ": " + def.id + ": bad Reputation amount '" + rest + "'");
                        }
                    }
                }
            }
            if (def.reward.choices.size() == 1 || int(def.reward.choices.size()) > max_reward_choices) {
                throw std::runtime_error(where + ": " + def.id + ": a reward choice needs 2 to 8 Choices");
            }
            def.reward.credits = int64_t(s.number("Credits", 0));
            def.reward.experience = int64_t(s.number("Xp", 0));
            def.reward.faction_points = int64_t(s.number("FactionPoints", 0));
            def.reward.buff_minutes = std::max(0.0, s.number("BuffMinutes", 0));
            def.reward.buff_name = s.get("BuffName").value_or(def.title);
            if (!def.reward.buff.empty() && def.reward.buff_minutes <= 0) {
                throw std::runtime_error(where + ": " + def.id + ": a Buff needs BuffMinutes");
            }
            add(std::move(def));
            current = &quests_.back();
        } else if (s.name == "step") {
            if (current == nullptr) {
                throw std::runtime_error(where + ": a [step] before any [quest]");
            }
            QuestStep step;
            const std::string kind = s.get("Kind").value_or("");
            const auto parsed = quest_step_kind_from_name(kind);
            if (!parsed) {
                throw std::runtime_error(where + ": " + current->id + ": unknown step Kind '" + kind + "'");
            }
            step.kind = *parsed;
            step.text = s.get("Text").value_or("");
            step.target = s.get("Target").value_or(s.get("Item").value_or(""));
            step.detail = s.get("Detail").value_or("");
            step.npc = s.get("Npc").value_or("");
            step.count = std::max(1, int(s.number("Count", 1)));
            step.drop_from = s.get("DropFrom").value_or("");
            // (DropChance is gone: a quest drop comes from every kill while the
            // step needs it, so clearing its camp is enough.)
            if (s.get("DropChance")) {
                throw std::runtime_error(where + ": " + current->id +
                                         ": DropChance is gone (every kill of DropFrom drops it while it's needed)");
            }
            step.track = s.get("Track").value_or("");
            if (const auto planet = s.get("Planet")) {
                step.planet = normalize_planet(*planet);
            } else {
                step.planet = current->planet;
            }
            step.comm_from = s.get("CommFrom").value_or("");
            step.comm = s.get("Comm").value_or("");
            step.turns = s.get("Turns").value_or("");
            step.instance = s.get("Instance").value_or("");
            if (!step.turns.empty() && step.kind != QuestStepKind::talk_to) {
                throw std::runtime_error(where + ": " + current->id + ": only a talk_to step Turns");
            }
            Vec3 point;
            double radius = 0;
            if (const auto position = s.get("Position"); position && galaxies_point(*position, point)) {
                step.where = point;
                step.radius = s.number("Radius", 15);
            } else if (const auto area = s.get("Area"); area && galaxies_point(*area, point, &radius)) {
                step.where = point;
                step.radius = radius > 0 ? radius : 50;
            }
            const auto need = [&](bool ok, const char* what) {
                if (!ok) throw std::runtime_error(where + ": " + current->id + ": a " + kind + " step needs " + what);
            };
            if (step.kind == QuestStepKind::battle) {
                // Battle = space (the default) or ground; Win = yes: only a victory counts.
                const std::string battle = s.get("Battle").value_or("space");
                need(same_ci(battle, "space") || same_ci(battle, "ground"), "Battle = space or ground");
                step.target = same_ci(battle, "ground") ? "ground" : "space";
                const std::string win = s.get("Win").value_or("no");
                step.win = same_ci(win, "yes") || same_ci(win, "true") || win == "1";
                step.skip_to = s.get("SkipTo").value_or("");
            }
            if (step.kind == QuestStepKind::event) {
                // EachPlace = yes: each of its places counts once (bug report 239).
                const std::string each = s.get("EachPlace").value_or("no");
                step.each_place = same_ci(each, "yes") || same_ci(each, "true") || each == "1";
                need(!step.each_place || step.count <= 31, "a Count of at most 31 with EachPlace");
            }
            if (step.kind == QuestStepKind::talk_to || step.kind == QuestStepKind::deliver) {
                step.gives = s.get("Gives").value_or("");  // handed over by them, the step done
            }
            if (step.kind == QuestStepKind::use) {
                // Each Position is an object ("x z", or "x z height" for one
                // off the ground: up a floor, down in a bunker).
                step.target = s.get("Object").value_or(step.target);
                step.look = s.get("Template").value_or("");
                step.gives = s.get("Gives").value_or("");
                int heights = 0;
                std::vector<std::string> needs;
                for (const auto& [key, value] : s.values) {
                    if (same_ci(key, "Object")) step.spot_names.push_back(value);
                    if (same_ci(key, "Template")) step.spot_looks.push_back(value);
                    if (same_ci(key, "Needs")) needs.push_back(value);
                    if (!same_ci(key, "Position")) continue;
                    std::istringstream in(value);
                    double x = 0, z = 0, y = 0;
                    if (!(in >> x >> z)) {
                        throw std::runtime_error(where + ": " + current->id + ": bad Position '" + value + "'");
                    }
                    if (in >> y) ++heights;
                    step.spots.push_back({-x, y, z});
                }
                need(!step.target.empty(), "an Object");
                need(!step.spots.empty() && int(step.spots.size()) <= max_quest_objects, "1 to 16 Positions");
                need(heights == 0 || heights == int(step.spots.size()), "a height on every Position or on none");
                // One Object (Template) for all, or one per Position.
                if (step.spot_names.size() <= 1) step.spot_names.clear();
                if (step.spot_looks.size() <= 1) step.spot_looks.clear();
                need(step.spot_names.empty() || step.spot_names.size() == step.spots.size(),
                     "one Object, or one per Position");
                need(step.spot_looks.empty() || step.spot_looks.size() == step.spots.size(),
                     "one Template, or one per Position");
                for (const std::string& value : needs) {
                    std::istringstream in(value);
                    int object = 0, count = 0;
                    std::string item;
                    need(bool(in >> object >> item >> count) && object >= 1 && object <= int(step.spots.size()) &&
                             count >= 1,
                         "Needs = <object number> <item> <count>");
                    step.spot_needs.resize(step.spots.size());
                    step.spot_needs[size_t(object - 1)] = {item, count};
                }
                need(step.drop_from.empty() || !step.spot_needs.empty(), "Needs for its DropFrom to give");
                step.spot_heights = heights > 0;
                step.where = step.spots.front();
                step.radius = s.number("Radius", 3);
                step.count = std::clamp(int(s.number("Count", double(step.spots.size()))), 1, int(step.spots.size()));
            }
            // Against the clock.
            step.time = std::max(0.0, s.number("Time", 0));
            {
                const std::string timed = s.get("Timed").value_or("no");
                step.timed = same_ci(timed, "yes") || same_ci(timed, "true") || timed == "1";
            }
            step.timeout_step = int(s.number("Timeout", 0)) - 1;  // checked once the quest's steps are all read
            step.timeout_text = s.get("TimeoutText").value_or("");
            // Dying on it (bug report 120): Death = the step to go back to, or no.
            if (const auto death = s.get("Death")) {
                step.death_step = same_ci(*death, "no") ? quest_no_death_step : int(s.number("Death", 0)) - 1;
                if (step.death_step != quest_no_death_step && step.death_step < 0) {
                    throw std::runtime_error(where + ": " + current->id + ": bad Death '" + *death +
                                             "' (a step number, or no)");
                }
            }
            using Key = std::pair<const char*, QuestAmbush*>;
            for (const auto& [key, ambush] : {Key{"Ambush", &step.ambush}, Key{"TimeoutAmbush", &step.timeout_ambush}}) {
                if (const auto text = s.get(key); text && !parse_ambush(*text, *ambush)) {
                    throw std::runtime_error(where + ": " + current->id + ": bad " + key + " '" + *text +
                                             "' (type count [waves])");
                }
            }
            if (step.kind == QuestStepKind::race) {
                // Each Position is a checkpoint ("x z"), in order; the first is the start.
                for (const auto& [key, value] : s.values) {
                    if (!same_ci(key, "Position")) continue;
                    if (!galaxies_point(value, point)) {
                        throw std::runtime_error(where + ": " + current->id + ": bad Position '" + value + "'");
                    }
                    step.spots.push_back(point);
                }
                need(step.spots.size() >= 2 && int(step.spots.size()) <= max_race_checkpoints,
                     "2 to 32 Positions (its checkpoints)");
                need(step.time > 0, "a Time");
                step.where = step.spots.front();
                step.radius = s.number("Radius", 12);
                step.count = int(step.spots.size());
                step.timed = false;  // its clock is its own
            }
            if (step.kind == QuestStepKind::apply) {
                // Item = what's used; Npc = a hub person, or On = a kill target.
                const auto yes = [&](const char* key) {
                    const std::string v = s.get(key).value_or("no");
                    return same_ci(v, "yes") || same_ci(v, "true") || v == "1";
                };
                step.on = s.get("On").value_or("");
                step.consume = yes("Consume");
                step.defeats = yes("Defeats");
                need(!step.target.empty(), "an Item");
                need(step.npc.empty() != step.on.empty(), "an Npc or an On (not both)");
                // Caught = <chance> [<type> <count> [waves]]: a townsperson turns
                // the player in; CaughtText says so.
                if (const auto caught = s.get("Caught")) {
                    need(same_ci(step.on, quest_citizens), "On = citizen for a Caught");
                    std::istringstream in(*caught);
                    need(bool(in >> step.caught_chance) && step.caught_chance > 0 && step.caught_chance < 1,
                         "Caught = <chance, 0 to 1> [<type> <count> [waves]]");
                    std::string rest;
                    std::getline(in, rest);
                    if (!trim(rest).empty()) {
                        need(parse_ambush(trim(rest), step.caught_ambush), "Caught's ambush as <type> <count> [waves]");
                    }
                    step.caught_text = s.get("CaughtText").value_or("");
                }
                need(!step.defeats || !same_ci(step.on, quest_citizens), "no Defeats on citizens");
            }
            if (step.kind == QuestStepKind::emote) {
                // Npc (repeated): who; Emote (repeated, one for all or one per
                // Npc): the socials that please each, a comma list.
                std::vector<std::string> emotes;
                for (const auto& [key, value] : s.values) {
                    if (same_ci(key, "Npc")) step.spot_names.push_back(value);
                    if (same_ci(key, "Emote")) emotes.push_back(value);
                }
                need(!step.spot_names.empty() && int(step.spot_names.size()) <= max_quest_objects, "1 to 16 Npcs");
                need(emotes.size() == 1 || emotes.size() == step.spot_names.size(), "one Emote, or one per Npc");
                for (size_t i = 0; i < step.spot_names.size(); ++i) {
                    std::vector<std::string> socials;
                    for (std::string& name : split_list(emotes[emotes.size() == 1 ? 0 : i])) {
                        if (!name.empty() && name.front() == '/') name.erase(0, 1);
                        socials.push_back(std::move(name));
                    }
                    need(!socials.empty(), "an Emote for every Npc");
                    step.emotes.push_back(std::move(socials));
                }
                step.npc = step.spot_names.front();
                step.count = std::clamp(int(s.number("Count", double(step.spot_names.size()))), 1,
                                        int(step.spot_names.size()));
            }
            if (step.kind == QuestStepKind::escort) {
                // Npc: who; Follower: their look (an object/mobile template);
                // Start: where they wait ("x z", or "x z height" indoors);
                // Position (Radius): where to bring them; Health.
                step.look = s.get("Follower").value_or("");
                const std::string start = s.get("Start").value_or("");
                std::istringstream in(start);
                double x = 0, z = 0, y = 0;
                need(bool(in >> x >> z), "a Start (x z [height])");
                step.spot_heights = bool(in >> y);
                step.spots = {Vec3{-x, step.spot_heights ? y : 0.0, z}};
                need(!step.npc.empty(), "an Npc (who's escorted)");
                need(step.where.has_value(), "a Position (where to bring them)");
                if (!s.get("Radius")) step.radius = 8;
                step.health = std::max(0.0, s.number("Health", 0));
            }
            switch (step.kind) {
            case QuestStepKind::go_to: need(step.where.has_value(), "a Position"); break;
            case QuestStepKind::kill: need(!step.target.empty(), "a Target"); break;
            case QuestStepKind::collect: need(!step.target.empty(), "an Item"); break;
            case QuestStepKind::talk_to: need(!step.npc.empty(), "an Npc"); break;
            case QuestStepKind::deliver: need(!step.target.empty() && !step.npc.empty(), "an Item and an Npc"); break;
            case QuestStepKind::quest: need(!step.target.empty(), "a Target (a quest's id)"); break;
            default: break;
            }
            need(step.kind != QuestStepKind::quest || !current->collection.empty(), "to be a Collection's slot");
            current->steps.push_back(std::move(step));
        }
    }
    // A collection's steps become its slots, a quest each (QuestDef::slots).
    std::vector<QuestDef> slots;
    for (size_t q = first; q < quests_.size(); ++q) {
        QuestDef& def = quests_[q];
        if (def.collection.empty()) continue;
        if (!def.pieces_from.empty() &&
            std::none_of(def.steps.begin(), def.steps.end(),
                         [](const QuestStep& step) { return step.kind == QuestStepKind::collect; })) {
            throw std::runtime_error(where + ": " + def.id + ": PiecesFrom gives pieces for collect slots, and it has none");
        }
        for (size_t i = 0; i < def.steps.size(); ++i) {
            QuestDef slot;
            slot.id = def.id + "/" + std::to_string(i + 1);
            slot.title = def.steps[i].text.empty() ? slot.id : def.steps[i].text;
            slot.planet = def.steps[i].planet;
            slot.level = def.level;
            slot.line = "collection";
            slot.slot_of = def.id;
            slot.steps.push_back(std::move(def.steps[i]));
            def.slots.push_back(slot.id);
            slots.push_back(std::move(slot));
        }
        if (def.slots.empty()) throw std::runtime_error(where + ": " + def.id + ": a Collection needs a [step] (a slot)");
        def.steps.clear();
    }
    for (QuestDef& slot : slots) add(std::move(slot));
    // Which steps happen aboard an instance (QuestStep::aboard).
    for (size_t q = first; q < quests_.size(); ++q) {
        QuestDef& def = quests_[q];
        for (size_t i = 0; i < def.steps.size(); ++i) def.steps[i].aboard = instance_of(def, int(i));
    }
    for (const QuestDef& def : quests_) {
        if (def.steps.empty() && def.collection.empty()) {
            throw std::runtime_error(where + ": " + def.id + " has no [step]s");
        }
        for (size_t i = 0; i < def.steps.size(); ++i) {
            const QuestStep& step = def.steps[i];
            if (step.timed && step.time <= 0 && timer_start(def, int(i)) < 0) {
                throw std::runtime_error(where + ": " + def.id + ": a Timed step carries on no step's Time");
            }
            if (step.timeout_step > int(i)) {
                throw std::runtime_error(where + ": " + def.id + ": Timeout must name a step at or before its own");
            }
            if (step.death_step > int(i)) {
                throw std::runtime_error(where + ": " + def.id + ": Death must name a step at or before its own");
            }
        }
    }
}

void QuestBook::add(QuestDef def) {
    if (index_.contains(def.id)) {
        throw std::runtime_error("quest " + def.id + " is defined twice");
    }
    for (size_t i = 0; i < def.steps.size(); ++i) {
        if (def.steps[i].aboard.empty()) def.steps[i].aboard = instance_of(def, int(i));
    }
    index_[def.id] = quests_.size();
    quests_.push_back(std::move(def));
    rehands_built_ = false;
    legacy_path_built_ = false;
}

const std::map<std::string, QuestBook::Rehand, std::less<>>& QuestBook::rehands() const {
    if (rehands_built_) return rehands_;
    rehands_.clear();
    for (const QuestDef& before : quests_) {
        for (const std::string& id : before.next) {
            const auto it = index_.find(id);
            if (it == index_.end()) continue;
            const QuestDef& def = quests_[it->second];
            if (!def.giver.empty() || !def.collection.empty() || def.steps.empty()) continue;
            std::string by;
            // A breadcrumb (one talk, to whoever offers the next quest) is
            // offered again by the one the quest before was turned in to,
            // when they're on its planet: the one it sends the player to
            // offers the next quest itself (Darklighter Cache's guard, admin
            // report 296).
            const QuestStep& last = before.steps.empty() ? def.steps[0] : before.steps.back();
            if (def.steps.size() == 1 && def.steps[0].kind == QuestStepKind::talk_to && !before.steps.empty() &&
                (last.kind == QuestStepKind::talk_to || last.kind == QuestStepKind::deliver) &&
                before.planet == def.planet && (last.planet.empty() || last.planet == def.planet)) {
                by = last.npc;
            }
            if (by.empty() && def.steps[0].kind == QuestStepKind::talk_to) by = def.steps[0].npc;
            for (auto step = before.steps.rbegin(); by.empty() && step != before.steps.rend(); ++step) {
                if (step->kind == QuestStepKind::talk_to || step->kind == QuestStepKind::deliver) by = step->npc;
            }
            if (by.empty()) by = before.giver;
            if (by.empty()) continue;
            Rehand& r = rehands_[def.id];
            if (r.by.empty()) r.by = by;
            r.after.push_back(before.id);
        }
    }
    rehands_built_ = true;
    return rehands_;
}

const std::string& QuestBook::regiver(std::string_view id) const {
    static const std::string none;
    const auto& all = rehands();
    const auto it = all.find(id);
    return it == all.end() ? none : it->second.by;
}

bool QuestBook::gives(const QuestDef& def, std::string_view giver, const std::vector<QuestProgress>& journal) const {
    if (!def.giver.empty()) return same_ci(def.giver, giver);
    const auto& all = rehands();
    const auto it = all.find(def.id);
    if (it == all.end() || !same_ci(it->second.by, giver) || find_progress(journal, def.id) != nullptr) return false;
    return std::any_of(it->second.after.begin(), it->second.after.end(), [&](const std::string& id) {
        const QuestProgress* p = find_progress(journal, id);
        return p != nullptr && p->done;
    });
}

bool QuestBook::on_legacy(std::string_view id) const {
    if (!legacy_path_built_) {
        legacy_path_.clear();
        for (const QuestDef& def : quests_) {
            if (def.line == "legacy") legacy_path_.insert(def.id);
        }
        // A breadcrumb to it: a talk to the Giver of a quest on it, after
        // what that quest needs (the Meatlump hideout's to its King).
        const auto leads_on = [&](const QuestDef& def) {
            if (def.steps.empty() || !def.giver.empty() || def.prerequisites.empty() ||
                def.steps.back().kind != QuestStepKind::talk_to) {
                return false;
            }
            return std::any_of(quests_.begin(), quests_.end(), [&](const QuestDef& to) {
                return legacy_path_.contains(to.id) && same_ci(to.giver, def.steps.back().npc) &&
                       std::any_of(def.prerequisites.begin(), def.prerequisites.end(), [&](const std::string& id) {
                           return std::find(to.prerequisites.begin(), to.prerequisites.end(), id) !=
                                  to.prerequisites.end();
                       });
            });
        };
        // And whatever hands on to it, a few links back.
        for (bool grew = true; grew;) {
            grew = false;
            for (const QuestDef& def : quests_) {
                if (legacy_path_.contains(def.id)) continue;
                const bool hands_on = std::any_of(def.next.begin(), def.next.end(),
                                                  [&](const std::string& next) { return legacy_path_.contains(next); });
                if (hands_on || leads_on(def)) {
                    legacy_path_.insert(def.id);
                    grew = true;
                }
            }
        }
        legacy_path_built_ = true;
    }
    return legacy_path_.contains(id);
}

std::vector<const QuestDef*> QuestBook::missed_hand_offs(const std::vector<QuestProgress>& journal,
                                                         const QuestStandings* standings, int level) const {
    std::vector<const QuestDef*> out;
    std::vector<QuestProgress> taking = journal;  // with those picked so far (one of a pair rules out the other)
    for (const QuestProgress& p : journal) {
        if (!p.done || !on_legacy(p.id)) continue;
        const QuestDef* def = find(p.id);
        if (def == nullptr || def->next.empty()) continue;
        // Its hand-off happened if any of its Next quests was taken (done,
        // underway, or the other side's), or a quest after it was (one
        // requiring it: the next quest, taken from its giver without the
        // breadcrumb): those are the player's business.
        if (std::any_of(def->next.begin(), def->next.end(),
                        [&](const std::string& id) { return find_progress(journal, id) != nullptr; })) {
            continue;
        }
        if (std::any_of(journal.begin(), journal.end(), [&](const QuestProgress& q) {
                const QuestDef* after = q.id.starts_with("mission:") ? nullptr : find(q.id);
                return after != nullptr && std::find(after->prerequisites.begin(), after->prerequisites.end(),
                                                     def->id) != after->prerequisites.end();
            })) {
            continue;
        }
        for (const std::string& id : def->next) {
            const QuestDef* next = find(id);
            if (next == nullptr || !can_accept(*next, taking, standings, level)) continue;
            out.push_back(next);
            taking.push_back({next->id, 0, 0, false});
        }
    }
    return out;
}

void QuestBook::set_world(const WorldSpawns* spawns, Vec3 origin) {
    spawns_ = spawns;
    origin_ = origin;
    missions_.clear();
}

void QuestBook::set_towns(std::vector<std::pair<std::string, Vec3>> towns) {
    towns_ = std::move(towns);
    missions_.clear();
}

const QuestDef* QuestBook::find(std::string_view id) const {
    if (id.starts_with("mission:city:")) return city_quests_ ? city_quests_(id) : nullptr;
    if (id.starts_with("mission:")) {
        return mission(id);
    }
    if (const auto it = index_.find(id); it != index_.end()) return &quests_[it->second];
    for (const auto& quests : elsewhere_) {
        if (const auto it = quests->find(id); it != quests->end()) return &it->second;
    }
    return nullptr;
}

QuestBook::Elsewhere QuestBook::elsewhere_of(const QuestBook& other, std::string_view planet) {
    const std::string tag = normalize_planet(planet);
    Elsewhere out;
    for (const QuestDef& def : other.quests_) {
        QuestDef copy = def;
        if (copy.planet.empty()) copy.planet = tag;
        for (QuestStep& step : copy.steps) {
            if (step.planet.empty()) step.planet = tag;
        }
        out.emplace(copy.id, std::move(copy));
    }
    return out;
}

void QuestBook::bind_city_quests(CityQuestLookup lookup, const void* owner) const {
    city_quests_ = std::move(lookup);
    city_quests_owner_ = owner;
}

void QuestBook::unbind_city_quests(const void* owner) const {
    if (city_quests_owner_ != owner) return;
    city_quests_ = nullptr;
    city_quests_owner_ = nullptr;
}

void QuestBook::add_elsewhere(std::shared_ptr<const Elsewhere> quests) {
    if (quests != nullptr && !quests->empty()) elsewhere_.push_back(std::move(quests));
}

std::vector<std::string> QuestBook::givers() const {
    std::vector<std::string> out;
    for (const QuestDef& def : quests_) {
        if (local(def) && !def.giver.empty() && std::find(out.begin(), out.end(), def.giver) == out.end()) {
            out.push_back(def.giver);
        }
    }
    for (const auto& [id, rehand] : rehands()) {
        const QuestDef* def = find(id);
        if (def != nullptr && local(*def) && std::find(out.begin(), out.end(), rehand.by) == out.end()) {
            out.push_back(rehand.by);
        }
    }
    return out;
}

// A destroy mission: travel to a lair (or a bandit camp) and clear it.
const QuestDef* QuestBook::mission(std::string_view id) const {
    if (const auto it = missions_.find(id); it != missions_.end()) {
        return &it->second;
    }
    if (spawns_ == nullptr) {
        return nullptr;
    }
    const std::string text(id);
    const bool lair = text.starts_with("mission:lair:");
    const bool camp = text.starts_with("mission:camp:");
    if (!lair && !camp) {
        return nullptr;
    }
    // After "mission:lair:" or "mission:camp:": "<planet>:<index>", or the index.
    std::string rest = text.substr(13);
    std::string planet;
    if (const size_t colon = rest.find(':'); colon != std::string::npos) {
        planet = rest.substr(0, colon);
        rest = rest.substr(colon + 1);
    }
    size_t index = 0;
    try {
        size_t used = 0;
        index = size_t(std::stoul(rest, &used));
        if (used != rest.size()) return nullptr;
    } catch (const std::exception&) {
        return nullptr;
    }
    QuestDef def;
    def.id = text;
    def.giver = "Mission Terminal";
    def.mission = true;
    if (!planet.empty() && !planet_.empty() && planet != planet_) {
        // Another planet's: its lairs aren't known here. Its step waits for
        // it (so progress keeps its place), and it's rebuilt there.
        const std::string shown = place_name(planet);
        def.planet = planet;
        def.title = std::format("Destroy: a {} on {}", lair ? "lair" : "camp", shown);
        def.summary = std::format("A mission taken on {}: finish it there.", shown);
        QuestStep clear;
        clear.kind = QuestStepKind::kill;
        clear.planet = planet;
        clear.target = lair ? "lair" : "camp";
        clear.text = std::format("Travel to the {} on {} and clear it", lair ? "lair" : "camp", shown);
        def.steps = {clear};
        def.done_text = "Mission complete. Payment has been transferred to your account.";
        return &missions_.emplace(text, std::move(def)).first->second;
    }
    Vec3 position;
    double radius = 0;
    int count = 0;
    int veterans = 0;  // (a camp's: each counted as two, admin report 380)
    int tier = 1;
    int level = 1;  // its creatures' (the toughest of its bandits')
    int64_t xp_each = 0;
    std::string target, name;
    if (lair) {
        if (index >= spawns_->lairs.size()) return nullptr;
        const LairSpawn& spawn = spawns_->lairs[index];
        const auto type = std::find_if(spawns_->creatures.begin(), spawns_->creatures.end(),
                                       [&](const CreatureArchetype& c) { return c.id == spawn.type_id; });
        if (type == spawns_->creatures.end()) return nullptr;
        position = spawn.position;
        radius = spawn.radius;
        count = std::max(1, lair_worth(spawn));  // (an alpha counts as two: admin report 383)
        tier = type->tier;
        level = type->level;
        xp_each = type->xp_reward;
        target = type->id;
        name = plural(type->name);
        def.title = "Destroy: " + type->name + " Lair";
    } else {
        if (index >= spawns_->camps.size()) return nullptr;
        const CampSpawn& spawn = spawns_->camps[index];
        position = spawn.position;
        radius = spawn.radius;
        // Its members everyone sees: not a quest-only foe (gate_spawns: a
        // story's boss with his gang) whom only those on its step meet.
        std::string gang;
        for (size_t i = 0; i < spawn.members.size(); ++i) {
            const std::string& member = spawn.members[i];
            if (spawn.gates.contains(member)) continue;
            // (A veteran counts as two: admin report 380.)
            const int worth = camp_member_worth(spawn, i);
            count += worth;
            veterans += worth > 1 ? 1 : 0;
            const auto type = std::find_if(spawns_->bandits.begin(), spawns_->bandits.end(),
                                           [&](const BanditArchetype& b) { return b.id == member; });
            if (type != spawns_->bandits.end()) {
                tier = std::max(tier, type->tier);
                level = std::max(level, type->level);
                xp_each = std::max(xp_each, type->xp_reward);
                gang = type->gang;
            }
        }
        if (gang.empty() || count == 0) return nullptr;
        target = gang;
        name = gang;
        def.title = "Destroy: " + spawn.name;
    }
    def.level = level;
    // Described from the nearest town (Stage 13), else the hub's origin.
    Vec3 from = origin_;
    std::string town = "the city";
    for (const auto& [town_name, center] : towns_) {
        if (town == "the city" || flat_distance(center, position) < flat_distance(from, position)) {
            from = center;
            town = town_name;
        }
    }
    const double distance = flat_distance(from, position);
    const std::string direction = describe_direction(from, position);
    def.summary = lair ? std::format("A lair of {} has been reported {} of {}. Destroy it: its {} will defend it.",
                                     name, direction, town, name)
                       : std::format("{} have set up camp {} of {}. Break it up: {} of them{}.", name, direction,
                                     town, count,
                                     veterans == 0 ? std::string()
                                     : std::format(" ({} veteran{}, each counting as two)", veterans,
                                                   veterans == 1 ? "" : "s"));
    // One step, its waypoint the place: a step to reach it first (it had
    // one) came only once its defenders, who come at a player well before
    // that, were dead (bug report 139).
    QuestStep clear;
    clear.kind = QuestStepKind::kill;
    // A lair: its den, as Galaxies' (its creatures come back while it stands).
    clear.target = lair ? lair_target(target) : target;
    clear.count = lair ? 1 : count;
    clear.where = position;
    clear.radius = radius + 45;
    // No distance in the step: one measured here (from the town) went stale
    // as soon as the player moved. The client adds where it is from the
    // player, live, from the waypoint (quest_screen.gd's step_label; bug
    // report 183). The summary keeps the town's, a fixed fact.
    clear.text = lair ? std::string("Destroy the lair") : std::format("Break up the camp: kill {}", name);
    def.steps = {clear};
    // Paid by danger and distance (ASSUMPTION: tuned against the creatures'
    // and bandits' own loot, so a mission is worth a few lairs' worth). The
    // danger is its level (planets climb to Galaxies' ranges: Naboo 15-30,
    // Dathomir 75-90), as tier 1-4 once paid 30-120 a head at levels 1-10.
    // Experience: a quarter of its defenders' (a lair's den counting as 3
    // kills), on top of the kills themselves, half each to weapon and armor
    // (docs/XP_BALANCE.md, Part 8, Weapons). Until 2026-12-22, half its foes'
    // and 20 a tier, times 8.
    def.reward.credits = int64_t((24 + 6 * level) * count + distance * 0.25);
    def.reward.experience = int64_t(std::llround(0.25 * double(xp_each) * double(count + (lair ? 3 : 0))));
    (void)tier;
    def.done_text = "Mission complete. Payment has been transferred to your account.";
    return &missions_.emplace(text, std::move(def)).first->second;
}

bool QuestBook::ruled_out(const QuestDef& def, const std::vector<QuestProgress>& journal) const {
    const auto names = [](const std::vector<std::string>& ids, std::string_view id) {
        return std::find(ids.begin(), ids.end(), id) != ids.end();
    };
    for (const QuestProgress& p : journal) {
        if (p.id == def.id) continue;
        if (names(def.excludes, p.id) || names(def.unless, p.id)) return true;
        const QuestDef* other = p.id.starts_with("mission:") ? nullptr : find(p.id);
        if (other != nullptr && names(other->excludes, def.id)) return true;
        // A breadcrumb (no Giver, one talk) is spent once the quest it leads
        // to is taken: one its person gives that needs what it needs (Find
        // Jem Lavar, once Agent of the Empire was taken from Jem, or started
        // for them before there were breadcrumbs: admin report 296).
        if (other != nullptr && def.giver.empty() && def.steps.size() == 1 &&
            def.steps[0].kind == QuestStepKind::talk_to && same_ci(other->giver, def.steps[0].npc) &&
            std::any_of(def.prerequisites.begin(), def.prerequisites.end(),
                        [&](const std::string& id) { return names(other->prerequisites, id); })) {
            return true;
        }
    }
    return false;
}

namespace {

bool standing_met(const QuestStanding& need, const QuestStandings* standings) {
    int64_t held = 0;
    if (standings != nullptr) {
        if (const auto it = standings->find(need.key); it != standings->end()) held = it->second;
    }
    return held >= need.amount;
}

}  // namespace

bool QuestBook::requirements_met(const QuestDef& def, const std::vector<QuestProgress>& journal,
                                 const QuestStandings* standings) const {
    const auto done = [&](const std::string& id) {
        const QuestProgress* p = find_progress(journal, id);
        return p != nullptr && p->done;
    };
    if (!std::all_of(def.prerequisites.begin(), def.prerequisites.end(), done)) return false;
    for (const QuestStanding& need : def.standing) {
        if (!standing_met(need, standings)) return false;
    }
    if (def.any_quests.empty() && def.any_standing.empty()) return true;
    return std::any_of(def.any_quests.begin(), def.any_quests.end(), done) ||
           std::any_of(def.any_standing.begin(), def.any_standing.end(),
                       [&](const QuestStanding& need) { return standing_met(need, standings); });
}

bool QuestBook::open_to(const QuestDef& def, const std::vector<QuestProgress>& journal,
                        const QuestStandings* standings, int level) const {
    if (!quest_level_met(def, level)) return false;
    if (const QuestProgress* p = find_progress(journal, def.id); p != nullptr && (!p->done || !def.repeatable)) {
        return false;
    }
    if (cooldown_left(def, journal) > 0) return false;
    return requirements_met(def, journal, standings) && !ruled_out(def, journal);
}

bool QuestBook::can_accept(const QuestDef& def, const std::vector<QuestProgress>& journal,
                           const QuestStandings* standings, int level, int more_missions) const {
    if (!open_to(def, journal, standings, level)) return false;
    // Getting Started quests have a pool of their own: they never fill the
    // journal against the rest, nor the rest against them.
    int active = 0, missions = 0, starter = 0;
    for (const QuestProgress& p : journal) {
        if (p.done) continue;
        const QuestDef* other = find(p.id);
        if (other != nullptr && collection_part(*other)) continue;  // (not the journal's)
        if (other != nullptr && other->line == "starter") {
            ++starter;
            continue;
        }
        (p.id.starts_with("mission:") ? missions : active) += 1;  // (missions, a pool of their own)
    }
    if (def.line == "starter") return starter < max_active_starter;
    if (def.mission) return missions < max_active_missions + std::max(0, more_missions);
    return active < max_active_quests;
}

bool QuestBook::has_work_left(std::string_view giver, const std::vector<QuestProgress>& journal,
                              const QuestStandings* /*standings*/) const {
    for (const QuestDef& def : quests_) {
        if (!local(def) || !same_ci(def.giver, giver)) continue;
        const QuestProgress* p = find_progress(journal, def.id);
        if (p == nullptr && ruled_out(def, journal)) continue;  // a branch not taken isn't work left
        if (p == nullptr || !p->done || def.repeatable) return true;
    }
    return false;
}

std::string QuestBook::giver_line(std::string_view giver, const std::vector<QuestProgress>& journal,
                                  const QuestStandings* /*standings*/) const {
    std::vector<const QuestDef*> left;
    for (const QuestDef& def : quests_) {
        if (!local(def) || !same_ci(def.giver, giver)) continue;
        const QuestProgress* p = find_progress(journal, def.id);
        if (p == nullptr && ruled_out(def, journal)) continue;
        if (p == nullptr || !p->done || def.repeatable) {
            if (!faction_work(def)) return def.line;  // (the first that isn't faction work, as before)
            left.push_back(&def);
        }
    }
    return giver_marker_line(left);
}

bool faction_work(const QuestDef& def) {
    const auto playable = [](const QuestStanding& s) {
        return std::find(playable_factions.begin(), playable_factions.end(), s.key) != playable_factions.end();
    };
    return std::any_of(def.standing.begin(), def.standing.end(), playable) ||
           std::any_of(def.any_standing.begin(), def.any_standing.end(), playable);
}

std::string giver_marker_line(const std::vector<const QuestDef*>& offered) {
    std::string line;
    bool plain = false;
    for (const QuestDef* def : offered) {
        if (faction_work(*def)) continue;
        if (line.empty() || def->line == "legacy") line = def->line;
        plain = true;
    }
    return plain || offered.empty() ? line : std::string(faction_giver_line);
}

std::vector<std::string> QuestBook::target_names(std::string_view target) const {
    std::vector<std::string> out;
    if (spawns_ == nullptr || target.empty()) return out;
    const auto add = [&](const std::string& name) {
        if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
    };
    for (const CreatureArchetype& c : spawns_->creatures) {
        if (target_matches(target, KillTags{c.id, "", false})) add(c.name);
        if (target_matches(target, KillTags{lair_target(c.id), "", false, true})) add(c.name + " Lair");
    }
    for (const BanditArchetype& b : spawns_->bandits) {
        if (target_matches(target, KillTags{b.id, b.gang, true})) add(b.name);
    }
    return out;
}

namespace {

std::optional<KillTags> tags_for(const WorldSpawns& spawns, std::string_view id, bool* boss = nullptr) {
    for (const CreatureArchetype& c : spawns.creatures) {
        if (c.id == id) {
            if (boss) *boss = c.boss;
            return KillTags{c.id, "", false};
        }
    }
    for (const BanditArchetype& b : spawns.bandits) {
        if (b.id == id) {
            if (boss) *boss = b.boss;
            return KillTags{b.id, b.gang, true};
        }
    }
    return std::nullopt;
}

// A step (quest id, step index) a quest-only foe isn't seen on (gate_spawns:
// those on its gate's steps alone see it), so it isn't among that step's
// foes. `step` null: any (it's counted).
using StepRef = std::pair<std::string, int>;
bool unseen_on(const std::shared_ptr<const QuestGate>& gate, const StepRef* step) {
    return gate && step != nullptr && std::find(gate->steps.begin(), gate->steps.end(), *step) == gate->steps.end();
}
bool unseen_on(const CampSpawn& camp, const std::string& member, const StepRef* step) {
    if (step == nullptr || camp.gates.empty()) return false;
    const auto it = camp.gates.find(member);
    return it != camp.gates.end() && unseen_on(it->second, step);
}

// How many of a camp's members a target stands for (those seen on `step`;
// a veteran as two: CampSpawn::worth).
int camp_holds(const WorldSpawns& spawns, const CampSpawn& camp, std::string_view prey, const StepRef* step = nullptr) {
    int n = 0;
    for (size_t i = 0; i < camp.members.size(); ++i) {
        const std::string& member = camp.members[i];
        const auto tags = tags_for(spawns, member);
        n += tags && target_matches(prey, *tags) && !unseen_on(camp, member, step) ? camp_member_worth(camp, i) : 0;
    }
    return n;
}

// The camps holding a target within quest_camp_reach of camp `index`
// (itself among them): a base's yards and rooms are one place to clear.
std::vector<size_t> camp_cluster(const WorldSpawns& spawns, size_t index, std::string_view prey,
                                 const StepRef* step = nullptr) {
    std::vector<size_t> out;
    for (size_t i = 0; i < spawns.camps.size(); ++i) {
        if (flat_distance(spawns.camps[i].position, spawns.camps[index].position) <= quest_camp_reach &&
            camp_holds(spawns, spawns.camps[i], prey, step) > 0) {
            out.push_back(i);
        }
    }
    return out;
}

int cluster_holds(const WorldSpawns& spawns, size_t index, std::string_view prey, const StepRef* step = nullptr) {
    int n = 0;
    for (const size_t i : camp_cluster(spawns, index, prey, step)) n += camp_holds(spawns, spawns.camps[i], prey, step);
    return n;
}

bool anywhere_target(std::string_view target) {
    return same_ci(target, "any") || same_ci(target, "creature") || same_ci(target, "bandit");
}

// How many of a collect step's item players hold already from the quest's
// earlier steps (a collect step counts what's held): the Count of the latest
// earlier collect step of it, none past a deliver step that hands it over.
int held_from_before(const QuestDef& def, size_t step_index) {
    const QuestStep& step = def.steps[step_index];
    if (step.kind != QuestStepKind::collect || step.target.empty()) return 0;
    for (size_t i = step_index; i > 0; --i) {
        const QuestStep& before = def.steps[i - 1];
        if (!same_ci(before.target, step.target)) continue;
        if (before.kind == QuestStepKind::collect) return std::min(before.count, step.count);
        if (before.kind == QuestStepKind::deliver) return 0;
    }
    return 0;
}

} // namespace

int QuestBook::clear_need(const QuestDef& def, size_t step_index, const WorldSpawns* spawns) {
    if (step_index >= def.steps.size()) return 0;
    const QuestStep& step = def.steps[step_index];
    const std::string& prey = quest_step_prey(step);
    if (prey.empty()) return 0;
    // A collect step's own: what's still to drop, as the items an earlier
    // step had players collect are in hand (the Legacy's Barada's Suspicions:
    // 5 fuel cells from the mechanics, then 12 in all, so 7 from the crew
    // chiefs; its bunker stood 12 crew chiefs, 8 once thinned, where 7 and 5
    // were enough: admin report 386).
    int need = quest_step_foes(step) - held_from_before(def, step_index);
    for (size_t i = step_index; i > 0; --i) {
        const QuestStep& before = def.steps[i - 1];
        const bool same_place = before.where.has_value() == step.where.has_value() &&
                                (!step.where || flat_distance(*before.where, *step.where) <= 1.0);
        if (!same_ci(quest_step_prey(before), prey) || before.planet != step.planet || !same_place) break;
        need += quest_step_foes(before);
    }
    if (spawns != nullptr) {
        const auto of_them = [&](const std::string& type) {
            const auto tags = tags_for(*spawns, type);
            return tags && target_matches(prey, *tags);
        };
        if (!step.ambush.empty() && of_them(step.ambush.type)) need -= step.ambush.count * step.ambush.waves;
        if (step_index > 0 && !def.steps[step_index - 1].turns.empty() && of_them(def.steps[step_index - 1].turns)) {
            --need;
        }
    }
    return std::max(0, need);
}

void QuestBook::fit_spawns(WorldSpawns& spawns, std::vector<std::string>* grown) const {
    const auto say = [&](const std::string& what, Vec3 at, int was, int now) {
        if (grown) grown->push_back(std::format("{} at {:.0f} {:.0f}: {} -> {}", what, 0.0 - at.x, at.z, was, now));
    };
    // (What it stands for, an alpha as two: lair_worth.)
    const auto grow_lair = [&](LairSpawn& lair, int to) {
        const int holds = lair_worth(lair);
        if (holds >= to) return;
        say("lair of " + lair.type_id, lair.position, holds, to);
        lair.count += to - holds;
    };
    // Its members of the kind cloned in turn, bosses never (nor a quest-only
    // foe the step doesn't see: gate_spawns).
    const auto grow_camp = [&](CampSpawn& camp, std::string_view prey, int more, const StepRef* on) {
        std::vector<std::string> kind;
        for (const std::string& member : camp.members) {
            bool boss = false;
            const auto tags = tags_for(spawns, member, &boss);
            if (tags && !boss && target_matches(prey, *tags) && !unseen_on(camp, member, on)) kind.push_back(member);
        }
        if (kind.empty() || more <= 0) return;
        const int was = int(camp.members.size());
        for (int i = 0; i < more; ++i) camp.members.push_back(kind[size_t(i) % kind.size()]);
        say("camp " + camp.name, camp.position, was, int(camp.members.size()));
    };
    for (const QuestDef& def : quests_) {
        for (size_t s = 0; s < def.steps.size(); ++s) {
            const QuestStep& step = def.steps[s];
            // Only this planet's steps (before a planet is set, only
            // untagged ones: the hub's own file).
            if (planet_.empty() ? !step.planet.empty() : !here(step)) continue;
            const std::string& prey = quest_step_prey(step);
            const int need = clear_need(def, s, &spawns);
            if (prey.empty() || need <= 0) continue;
            const StepRef here_ref{def.id, int(s)};
            const StepRef* on = &here_ref;  // (its quest-only foes: those it sees)
            if (step.where && step.kind != QuestStepKind::use) {  // (a use step's spot is its objects', not where its drops fall)
                // All of them in its area count; short, the largest there grows.
                int there = 0, most = 0;
                LairSpawn* big_lair = nullptr;
                CampSpawn* big_camp = nullptr;
                for (LairSpawn& lair : spawns.lairs) {
                    const auto tags = tags_for(spawns, lair.type_id);
                    if (!tags || !target_matches(prey, *tags) || unseen_on(lair.gate, on) ||
                        flat_distance(*step.where, lair.position) > step.radius + lair.radius) {
                        continue;
                    }
                    const int n = lair_worth(lair);
                    there += n;
                    if (n > most) most = n, big_lair = &lair, big_camp = nullptr;
                }
                // (The largest that can grow: a camp of bosses alone can't,
                // a miniboss's escort a body fewer beside it, admin report 387.)
                const auto grows = [&](const CampSpawn& camp) {
                    return std::any_of(camp.members.begin(), camp.members.end(), [&](const std::string& m) {
                        bool boss = false;
                        const auto tags = tags_for(spawns, m, &boss);
                        return tags && !boss && target_matches(prey, *tags) && !unseen_on(camp, m, on);
                    });
                };
                for (CampSpawn& camp : spawns.camps) {
                    if (flat_distance(*step.where, camp.position) > step.radius + camp.radius) continue;
                    const int n = camp_holds(spawns, camp, prey, on);
                    there += n;
                    if (n > most && grows(camp)) most = n, big_camp = &camp, big_lair = nullptr;
                }
                if (there >= need) continue;
                if (big_lair) grow_lair(*big_lair, lair_worth(*big_lair) + need - there);
                if (big_camp) grow_camp(*big_camp, prey, need - there, on);
                continue;
            }
            if (anywhere_target(prey)) continue;  // met anywhere
            // Its waypoint is the nearest place holding enough (nearest_of):
            // every lair of its kind holds enough; else, if no camp (with
            // its neighbours, camp_cluster) does, the one holding the most
            // grows, its camps in turn (the smallest first).
            bool lairs = false;
            for (LairSpawn& lair : spawns.lairs) {
                const auto tags = tags_for(spawns, lair.type_id);
                if (!tags || !target_matches(prey, *tags) || unseen_on(lair.gate, on)) continue;
                lairs = true;
                grow_lair(lair, need);
            }
            if (lairs) continue;
            size_t big = spawns.camps.size();
            int most = 0;
            for (size_t i = 0; i < spawns.camps.size(); ++i) {
                if (camp_holds(spawns, spawns.camps[i], prey, on) == 0) continue;
                if (const int n = cluster_holds(spawns, i, prey, on); n > most) most = n, big = i;
            }
            if (big == spawns.camps.size() || most >= need) continue;
            const std::vector<size_t> cluster = camp_cluster(spawns, big, prey, on);
            std::vector<int> size(cluster.size()), more(cluster.size(), 0);
            std::vector<bool> grows(cluster.size());
            for (size_t k = 0; k < cluster.size(); ++k) {
                const CampSpawn& camp = spawns.camps[cluster[k]];
                size[k] = int(camp.members.size());
                grows[k] = std::any_of(camp.members.begin(), camp.members.end(), [&](const std::string& m) {
                    bool boss = false;
                    const auto tags = tags_for(spawns, m, &boss);
                    return tags && !boss && target_matches(prey, *tags) && !unseen_on(camp, m, on);
                });
            }
            for (int left = need - most; left > 0; --left) {
                size_t pick = cluster.size();
                for (size_t k = 0; k < cluster.size(); ++k) {
                    if (grows[k] && (pick == cluster.size() || size[k] + more[k] < size[pick] + more[pick])) pick = k;
                }
                if (pick == cluster.size()) break;  // only bosses of the kind
                ++more[pick];
            }
            for (size_t k = 0; k < cluster.size(); ++k) grow_camp(spawns.camps[cluster[k]], prey, more[k], on);
        }
    }
}

std::vector<QuestOnlyFoe> QuestBook::gate_spawns(WorldSpawns& spawns, const std::vector<HubSource>* sources,
                                                 bool apply) const {
    // A placement read from a file under a dungeons folder (docs/DUNGEONS.md).
    const auto dungeon = [&](HubPlaceKind kind, size_t index) {
        if (sources == nullptr) return false;
        for (const HubSource& src : *sources) {
            if (src.kind != kind || src.index != index) continue;
            for (const auto& part : src.file) {
                if (same_ci(part.string(), "dungeons")) return true;
            }
            return false;
        }
        return false;
    };
    struct Seen {
        QuestOnlyFoe foe;
        bool boss = false;
        int need = 0;          // the most a step naming it needs
        bool story = true;     // only non-repeatable quests (no missions) name it
    };
    std::map<std::string, Seen, std::less<>> found;
    for (const QuestDef& def : quests_) {
        for (size_t s = 0; s < def.steps.size(); ++s) {
            const QuestStep& step = def.steps[s];
            if (planet_.empty() ? !step.planet.empty() : !here(step)) continue;  // (as fit_spawns)
            // Its foes, and what an apply step uses its item on (that it
            // defeats them or not: they're to be seen on it).
            const std::string& prey = quest_step_prey(step);
            const std::string& named = !prey.empty() ? prey : step.kind == QuestStepKind::apply ? step.on : prey;
            if (named.empty() || anywhere_target(named)) continue;
            bool boss = false;
            const auto tags = tags_for(spawns, named, &boss);
            if (!tags || !same_ci(tags->type_id, named)) continue;  // (a gang, a lair's den: not one by name)
            Seen& seen = found[tags->type_id];
            seen.foe.type_id = tags->type_id;
            seen.boss = boss;
            seen.need = std::max(seen.need, clear_need(def, s, &spawns));
        }
    }
    // The steps it's seen on: every step here whose foes (or apply step's
    // On) it's among, by name or by its gang (the Local Pirates' crewmen,
    // fought with their gang before their computers are taken); not one
    // after "any", "bandit" or "creature".
    std::vector<std::pair<Seen*, KillTags>> kinds;
    for (auto& [id, seen] : found) {
        if (const auto tags = tags_for(spawns, id)) kinds.emplace_back(&seen, *tags);
    }
    for (const QuestDef& def : quests_) {
        for (size_t s = 0; s < def.steps.size(); ++s) {
            const QuestStep& step = def.steps[s];
            if (planet_.empty() ? !step.planet.empty() : !here(step)) continue;
            const std::string& prey = quest_step_prey(step);
            const std::string& named = !prey.empty() ? prey : step.kind == QuestStepKind::apply ? step.on : prey;
            if (named.empty() || anywhere_target(named)) continue;
            for (auto& [seen, tags] : kinds) {
                if (!target_matches(named, tags)) continue;
                seen->foe.steps.emplace_back(def.id, int(s));
                if (def.repeatable || def.mission) seen->story = false;
            }
        }
    }
    std::vector<QuestOnlyFoe> out;
    for (auto& [id, seen] : found) {
        QuestOnlyFoe& foe = seen.foe;
        bool mission_camp = false, in_dungeon = false;
        for (size_t i = 0; i < spawns.lairs.size(); ++i) {
            if (!same_ci(spawns.lairs[i].type_id, id)) continue;
            foe.placed += lair_worth(spawns.lairs[i]);
            in_dungeon = in_dungeon || dungeon(HubPlaceKind::lair, i);
        }
        for (size_t i = 0; i < spawns.camps.size(); ++i) {
            const CampSpawn& camp = spawns.camps[i];
            const int n = int(std::count_if(camp.members.begin(), camp.members.end(),
                                            [&](const std::string& m) { return same_ci(m, id); }));
            if (n == 0) continue;
            foe.placed += n;
            mission_camp = mission_camp || camp.missions;
            in_dungeon = in_dungeon || dungeon(HubPlaceKind::camp, i);
        }
        // Placed for that step, by name: a boss, or no more than it needs.
        if (foe.placed == 0 || (!seen.boss && foe.placed > seen.need)) continue;
        for (const CreatureArchetype& c : spawns.creatures) {
            if (c.id == id) {
                foe.name = c.name;
                foe.hostile = c.behavior == CreatureBehavior::aggressive || c.behavior == CreatureBehavior::territorial;
            }
        }
        for (const BanditArchetype& b : spawns.bandits) {
            if (b.id == id) {
                foe.name = b.name;
                foe.hostile = true;
            }
        }
        foe.boss = seen.boss;
        foe.shared = in_dungeon ? "dungeon" : !seen.story ? "repeatable" : mission_camp && !seen.boss ? "missions" : "";
        if (apply && foe.shared.empty()) {
            const auto gate = std::make_shared<const QuestGate>(QuestGate{foe.steps});
            for (LairSpawn& lair : spawns.lairs) {
                if (same_ci(lair.type_id, id)) lair.gate = gate;
            }
            for (CampSpawn& camp : spawns.camps) {
                for (const std::string& m : camp.members) {
                    if (same_ci(m, id)) camp.gates[m] = gate;
                }
            }
        }
        out.push_back(std::move(foe));
    }
    return out;
}

std::optional<Vec3> QuestBook::nearest_of(std::string_view target, Vec3 from, int need) const {
    if (spawns_ == nullptr || target.empty()) return std::nullopt;
    // The nearest holding enough, else the one holding the most.
    std::optional<Vec3> enough, fullest;
    double enough_distance = 0;
    int most = 0;
    const auto consider = [&](Vec3 at, int holds) {
        const double d = flat_distance(from, at);
        if (holds >= need && (!enough || d < enough_distance)) {
            enough = at;
            enough_distance = d;
        }
        if (holds > most) {
            most = holds;
            fullest = at;
        }
    };
    // A lair or camp with a Height (on a cave's, a bunker's floor) is there,
    // not on the terrain over it: the client stands a waypoint with a height
    // over it and drops one without (y 0) onto the first floor under the sky,
    // so the sand splitters' leaders' waypoint, 30 m down in their cave, hung
    // at the sand over it (admin report 378). A height of 0 itself is nudged
    // off 0, which the client reads as none.
    const auto placed = [](Vec3 at, const std::optional<double>& height) {
        if (height) at.y = std::abs(*height) < 0.001 ? 0.001 : *height;
        return at;
    };
    for (const LairSpawn& lair : spawns_->lairs) {
        if (target_matches(target, KillTags{lair_target(lair.type_id), "", false, true})) {
            consider(placed(lair.position, lair.height), need);  // its den
        } else if (target_matches(target, KillTags{lair.type_id, "", false})) {
            consider(placed(lair.position, lair.height), lair_worth(lair));  // (an alpha as two)
        }
    }
    for (size_t i = 0; i < spawns_->camps.size(); ++i) {
        const CampSpawn& camp = spawns_->camps[i];
        if (camp_holds(*spawns_, camp, target) > 0) {
            consider(placed(camp.position, camp.height), cluster_holds(*spawns_, i, target));  // with its neighbours
        }
    }
    return enough ? enough : fullest;
}

std::optional<double> QuestBook::floor_near(std::string_view target, Vec3 at, double radius) const {
    if (spawns_ == nullptr || target.empty()) return std::nullopt;
    // The nearest of the target's lairs and camps whose area meets the
    // step's: the place its foes are. Only that one's Height counts, so a
    // wide area round a camp on the terrain doesn't take a cave's floor
    // nearby (as nearest_of: 0 nudged off 0, which the client reads as none).
    double best = 1e300;
    std::optional<double> floor;
    const auto consider = [&](Vec3 place, double reach, const std::optional<double>& height) {
        const double d = flat_distance(at, place);
        if (d > radius + reach || d >= best) return;
        best = d;
        floor = height ? std::optional<double>(std::abs(*height) < 0.001 ? 0.001 : *height) : std::nullopt;
    };
    for (const LairSpawn& lair : spawns_->lairs) {
        if (target_matches(target, KillTags{lair_target(lair.type_id), "", false, true}) ||
            target_matches(target, KillTags{lair.type_id, "", false})) {
            consider(lair.position, lair.radius, lair.height);
        }
    }
    for (const CampSpawn& camp : spawns_->camps) {
        if (camp_holds(*spawns_, camp, target) > 0) consider(camp.position, camp.radius, camp.height);
    }
    return floor;
}

std::string QuestBook::why_none(std::string_view giver, const std::vector<QuestProgress>& journal,
                                const QuestStandings* standings, int level) const {
    if (!offered_by(giver, journal, standings, level).empty()) return "";
    const std::string name(giver);
    // A daily done already: when it's offered again.
    for (const QuestDef& def : quests_) {
        if (!local(def) || !same_ci(def.giver, giver)) continue;
        if (const int64_t left = cooldown_left(def, journal); left > 0) {
            const int64_t hours = left / 3600, minutes = (left % 3600 + 59) / 60;
            return hours > 0 ? std::format("{} has {} for you again in {} h {} min.", name, def.title, hours, minutes)
                             : std::format("{} has {} for you again in {} min.", name, def.title, std::max<int64_t>(1, minutes));
        }
    }
    for (const QuestDef& def : quests_) {
        const QuestProgress* p = find_progress(journal, def.id);
        if (same_ci(def.giver, giver) && p != nullptr && !p->done) {
            return std::format("You're already doing {} for {}.", def.title, name);
        }
    }
    for (const QuestDef& def : quests_) {
        if (!local(def) || !same_ci(def.giver, giver) || find_progress(journal, def.id) != nullptr ||
            ruled_out(def, journal)) {
            continue;
        }
        for (const std::string& required : def.prerequisites) {
            const QuestProgress* p = find_progress(journal, required);
            if (p != nullptr && p->done) continue;
            const QuestDef* first = find(required);
            if (first == nullptr) continue;
            return first->giver.empty() || same_ci(first->giver, giver)
                       ? std::format("{} has work for you after {}.", name, first->title)
                       : std::format("{} has work for you after {} ({}).", name, first->title, first->giver);
        }
        // A standing short (or none of the alternatives met).
        const auto said = [&](const QuestStanding& need) {
            const auto it = standing_names_.find(need.key);
            const std::string who = it != standing_names_.end() ? it->second : need.key;
            const RepTier tier = reputation_tier(need.amount);
            return reputation_threshold(tier) == need.amount
                       ? std::format("{} standing with {}", reputation_tier_name(tier), who)
                       : std::format("{} standing with {}", need.amount, who);
        };
        for (const QuestStanding& need : def.standing) {
            if (!standing_met(need, standings)) {
                return std::format("{} has work for you once you have {}.", name, said(need));
            }
        }
        if (!requirements_met(def, journal, standings)) {
            std::vector<std::string> alts;
            for (const std::string& id : def.any_quests) {
                if (const QuestDef* q = find(id)) alts.push_back(q->title);
            }
            for (const QuestStanding& need : def.any_standing) alts.push_back(said(need));
            std::string list;
            for (size_t i = 0; i < alts.size(); ++i) {
                list += (i == 0 ? "" : i + 1 == alts.size() ? " or " : ", ") + alts[i];
            }
            if (!list.empty()) return std::format("{} has work for you after {}.", name, list);
        }
    }
    int active = 0, starter = 0;
    for (const QuestProgress& p : journal) {
        if (p.done) continue;
        const QuestDef* other = find(p.id);
        if (other != nullptr && collection_part(*other)) continue;
        if (p.id.starts_with("mission:")) continue;  // (missions, a pool of their own)
        (other != nullptr && other->line == "starter" ? starter : active) += 1;
    }
    bool offers_starter = false, offers_other = false;
    int opens_at = 0;  // the lowest combat level work held back for it opens at
    for (const QuestDef& def : quests_) {
        if (!local(def) || !gives(def, giver, journal) || !open_to(def, journal, standings)) continue;
        if (!quest_level_met(def, level)) {
            opens_at = opens_at == 0 ? quest_open_level(def) : std::min(opens_at, quest_open_level(def));
            continue;
        }
        (def.line == "starter" ? offers_starter : offers_other) = true;
    }
    if (offers_starter && starter >= max_active_starter) {
        return std::format("You're on {} Getting Started quests already: finish one first.", max_active_starter);
    }
    if (offers_other && active >= max_active_quests) {
        return std::format("Your journal is full ({} quests).", max_active_quests);
    }
    if (opens_at > 0) return std::format("{} has work for you once you're combat level {}.", name, opens_at);
    return std::format("{} has no more work for you.", name);
}

std::vector<const QuestDef*> QuestBook::offered_by(std::string_view giver, const std::vector<QuestProgress>& journal,
                                                   const QuestStandings* standings, int level) const {
    std::vector<const QuestDef*> out;
    for (const QuestDef& def : quests_) {
        if (local(def) && gives(def, giver, journal) && can_accept(def, journal, standings, level)) {
            out.push_back(&def);
        }
    }
    return out;
}

std::vector<const QuestDef*> QuestBook::missions(double now, const std::vector<QuestProgress>& journal,
                                                 size_t count, const Vec3* from, int level) const {
    const Vec3 origin = from != nullptr ? *from : origin_;
    std::vector<std::pair<uint64_t, std::string>> candidates;
    if (spawns_ == nullptr) {
        return {};
    }
    const uint64_t window = uint64_t(std::max(0.0, now) / 600);
    const auto consider = [&](const std::string& id, Vec3 position) {
        const double distance = flat_distance(origin, position);
        if (distance >= 300 && distance <= 3000 && find_progress(journal, id) == nullptr) {
            candidates.emplace_back(mix(window * 0x100000001B3ull ^ std::hash<std::string>{}(id)), id);
        }
    };
    // Named with the planet, so one carried elsewhere isn't another's lair.
    const std::string where = planet_.empty() ? std::string() : planet_ + ":";
    for (size_t i = 0; i < spawns_->lairs.size(); ++i) {
        // (Not a quest-only foe's: unseen by those not on its steps, gate_spawns.)
        if (spawns_->lairs[i].gate) continue;
        consider(std::format("mission:lair:{}{}", where, i), spawns_->lairs[i].position);
    }
    for (size_t i = 0; i < spawns_->camps.size(); ++i) {
        const CampSpawn& camp = spawns_->camps[i];
        if (camp.missions && std::any_of(camp.members.begin(), camp.members.end(),
                                         [&](const std::string& m) { return !camp.gates.contains(m); })) {
            consider(std::format("mission:camp:{}{}", where, i), spawns_->camps[i].position);
        }
    }
    std::sort(candidates.begin(), candidates.end());
    std::vector<const QuestDef*> out;
    for (const auto& [key, id] : candidates) {
        if (out.size() >= count) break;
        if (const QuestDef* def = find(id); def != nullptr && quest_level_met(*def, level)) {
            out.push_back(def);
        }
    }
    std::sort(out.begin(), out.end(), [&](const QuestDef* a, const QuestDef* b) {
        return flat_distance(origin, *a->steps[0].where) < flat_distance(origin, *b->steps[0].where);
    });
    return out;
}

int QuestBook::objects_used(int count) {
    return std::popcount(uint32_t(count));
}

bool QuestBook::object_used(int count, int index) {
    return index >= 0 && index < 32 && (uint32_t(count) >> index & 1u) != 0;
}

int QuestBook::step_done(const QuestStep& step, int count) {
    const bool mask = step.kind == QuestStepKind::use || step.kind == QuestStepKind::emote ||
                      (step.kind == QuestStepKind::event && step.each_place);
    return mask ? objects_used(count) : count;
}

bool QuestBook::matches(const QuestStep& step, const KillTags& tags, Vec3 at) {
    return step.kind == QuestStepKind::kill && target_matches(step.target, tags) && in_area(step, tags, at);
}

bool QuestBook::in_area(const QuestStep& step, const KillTags& tags, Vec3 at) {
    return inside(step, at) ||
           (tags.home && flat_distance(*step.where, *tags.home) <= step.radius + tags.home_radius);
}

// Whether a kill at `at` (of one living at tags.home) is about a step's
// place: in its area, or within quest_camp_reach round it.
static bool near_spot(const QuestStep& step, const KillTags& tags, Vec3 at) {
    return step.where && (flat_distance(*step.where, at) <= step.radius + quest_camp_reach ||
                          (tags.home && flat_distance(*step.where, *tags.home) <=
                                            step.radius + tags.home_radius + quest_camp_reach));
}

bool QuestBook::guards(const QuestDef& def, int step, const KillTags& tags, Vec3 at) {
    if (step < 0 || step + 1 >= int(def.steps.size())) return false;
    const QuestStep& go = def.steps[size_t(step)];
    const QuestStep& next = def.steps[size_t(step) + 1];
    if (go.kind != QuestStepKind::go_to || !go.instance.empty() || next.planet != go.planet ||
        !near_spot(go, tags, at)) {
        return false;
    }
    return matches(next, tags, at) || early(def, step + 1, tags, at) || drops_early(def, step + 1, tags, at) >= 0 ||
           (next.kind == QuestStepKind::collect && !next.drop_from.empty() && target_matches(next.drop_from, tags) &&
            in_area(next, tags, at));
}

int QuestBook::drops_early(const QuestDef& def, int step, const KillTags& tags, Vec3 at) {
    if (step < 0 || step + 1 >= int(def.steps.size())) return -1;
    const QuestStep& now = def.steps[size_t(step)];
    // (Past another kill step of the fight: the gang, then its officers.)
    int c = step + 1;
    if (def.steps[size_t(c)].kind == QuestStepKind::kill && c + 1 < int(def.steps.size()) &&
        def.steps[size_t(c)].planet == now.planet) {
        ++c;
    }
    const QuestStep& next = def.steps[size_t(c)];
    if (now.kind != QuestStepKind::kill || next.kind != QuestStepKind::collect || next.drop_from.empty() ||
        next.planet != now.planet || !target_matches(next.drop_from, tags) || !in_area(next, tags, at)) {
        return -1;
    }
    return next.where || !now.where || near_spot(now, tags, at) ? c : -1;
}

bool QuestBook::early(const QuestDef& def, int step, const KillTags& tags, Vec3 at) {
    if (step < 0 || step + 1 >= int(def.steps.size())) return false;
    const QuestStep& now = def.steps[size_t(step)];
    const QuestStep& next = def.steps[size_t(step) + 1];
    if (now.kind != QuestStepKind::kill || next.kind != QuestStepKind::kill || next.planet != now.planet ||
        matches(now, tags, at) || !matches(next, tags, at)) {
        return false;
    }
    return next.where || !now.where || near_spot(now, tags, at);
}

int QuestBook::timer_start(const QuestDef& def, int step) {
    for (int i = std::min(step, int(def.steps.size()) - 1); i >= 0; --i) {
        const QuestStep& s = def.steps[size_t(i)];
        if (s.kind == QuestStepKind::race) return i == step ? i : -1;
        if (s.time > 0) return i;
        if (!s.timed) return -1;
    }
    return -1;
}

int QuestBook::timeout_step(const QuestDef& def, int start) {
    if (start < 0 || start >= int(def.steps.size())) return -1;
    const QuestStep& timer = def.steps[size_t(start)];
    if (timer.timeout_step >= 0) return springs_again(def, timer.timeout_step);
    // No Timeout: back to the talk, use or place that set the clock going,
    // to be done again before it runs again (bug report 169: Darklighter
    // Cache's looters, out of time, started their 15 minutes over at once,
    // the player 4 km off in Mos Eisley; now it's back to the guard). A
    // race keeps its own start; so does a clock with nothing before it to
    // go back to, or with a step before it that's against the clock too.
    if (timer.kind != QuestStepKind::race && start > 0) {
        const QuestStep& before = def.steps[size_t(start - 1)];
        if ((before.kind == QuestStepKind::talk_to || before.kind == QuestStepKind::use ||
             before.kind == QuestStepKind::go_to) &&
            timer_start(def, start - 1) < 0) {
            return start - 1;
        }
    }
    return springs_again(def, start);
}

int QuestBook::springs_again(const QuestDef& def, int back) {
    if (back <= 0 || back >= int(def.steps.size())) return back;
    // A step's own Ambush springs only as it starts: from the step before
    // it (a talk, a use, a place reached), done again, it springs again.
    const QuestStep& at = def.steps[size_t(back)];
    const QuestStep& before = def.steps[size_t(back - 1)];
    if (!at.ambush.empty() && at.kind != QuestStepKind::escort && before.ambush.empty() &&
        (before.kind == QuestStepKind::talk_to || before.kind == QuestStepKind::use ||
         before.kind == QuestStepKind::go_to)) {
        return back - 1;
    }
    return back;
}

void QuestBook::advance(QuestProgress& progress, const QuestDef& def, QuestEffects& effects) const {
    // A step that sends the player to an instance (the Corvette's pilot).
    if (progress.step >= 0 && progress.step < int(def.steps.size()) &&
        !def.steps[size_t(progress.step)].instance.empty()) {
        effects.boarding.emplace_back(def.id, def.steps[size_t(progress.step)].instance);
    }
    ++progress.step;
    // Kills made for it already (early): where its count starts.
    progress.count = progress.ahead;
    progress.ahead = 0;
    effects.changed = true;
    // A Timed step carries the countdown on; anything else stops it (a new
    // Time starts its own, from tick).
    if (progress.step >= int(def.steps.size()) || !def.steps[size_t(progress.step)].timed ||
        def.steps[size_t(progress.step)].time > 0) {
        progress.deadline = 0;
    }
    if (progress.step >= int(def.steps.size()) && !def.reward.choices.empty()) {
        effects.notes.push_back({def.id, def.title + ": choose your reward in the quest log"});
    } else if (progress.step >= int(def.steps.size())) {
        progress.done = true;
        progress.finished = now_seconds();
        effects.completed.push_back(def.id);
        effects.notes.push_back({def.id, "Quest complete: " + def.title});
    } else {
        const QuestStep& step = def.steps[size_t(progress.step)];
        effects.notes.push_back({def.id, def.title + ": " + step.text});
        if (!step.comm.empty()) effects.comms.push_back({def.id, step.comm_from, step.comm});
        // (An escort's ambush waits for its person to follow: on_escort.)
        if (!step.ambush.empty() && step.kind != QuestStepKind::escort) {
            effects.ambushes.push_back({def.id, step.ambush});
        }
        if (step.kind == QuestStepKind::kill && progress.count > 0 && progress.count >= step.count) {
            advance(progress, def, effects);  // done already, early
        } else if (progress.count > 0) {
            effects.notes.push_back({def.id, std::format("{}: {}/{}", step.text, progress.count, step.count)});
        }
    }
}

std::string QuestBook::instance_of(const QuestDef& def, int step) {
    // Back from the step before it: an escape done first means outside; a
    // step with an Instance, inside that one.
    for (int i = std::min(step, int(def.steps.size())) - 1; i >= 0; --i) {
        const QuestStep& s = def.steps[size_t(i)];
        if (!s.instance.empty()) return s.instance;
        if (s.kind == QuestStepKind::event && same_ci(s.target, "escape")) return {};
    }
    return {};
}

bool QuestBook::fit_saved(std::vector<QuestProgress>& journal) const {
    bool any = false;
    for (QuestProgress& p : journal) {
        const QuestDef* def = p.done ? nullptr : find(p.id);
        if (def == nullptr || def->steps.empty() || !def->reward.choices.empty() ||
            p.step < int(def->steps.size())) {
            continue;
        }
        p.step = int(def->steps.size()) - 1;
        p.deadline = 0;
        any = true;
    }
    return any;
}

bool QuestBook::rewind_instances(std::vector<QuestProgress>& journal, std::string_view keep) const {
    bool any = false;
    for (QuestProgress& p : journal) {
        const QuestDef* def = p.done ? nullptr : find(p.id);
        if (def == nullptr) continue;
        const std::string inside = instance_of(*def, p.step);
        if (inside.empty() || (!keep.empty() && same_ci(inside, keep))) continue;
        for (int i = std::min(p.step, int(def->steps.size())) - 1; i >= 0; --i) {
            if (def->steps[size_t(i)].instance.empty()) continue;
            p.step = i;
            p.count = 0;
            p.ahead = 0;
            p.deadline = 0;
            any = true;
            break;
        }
    }
    return any;
}

bool detail_matches(std::string_view wanted, std::string_view tags) {
    for (size_t at = 0; at <= tags.size();) {
        size_t end = tags.find(',', at);
        if (end == std::string_view::npos) end = tags.size();
        std::string_view tag = tags.substr(at, end - at);
        while (!tag.empty() && tag.front() == ' ') tag.remove_prefix(1);
        while (!tag.empty() && tag.back() == ' ') tag.remove_suffix(1);
        if (same_ci(tag, wanted)) return true;
        at = end + 1;
    }
    return false;
}

namespace {

// Drops finished missions and repeatable quests: nothing to keep them for
// (but a repeatable one's with a Cooldown, while it lasts: when it was done
// says when it's offered again). A finished quest this book doesn't know
// (another planet's) is kept: it's still somebody's prerequisite there.
void tidy(std::vector<QuestProgress>& journal, const QuestBook& book) {
    std::erase_if(journal, [&](const QuestProgress& p) {
        if (!p.done) return false;
        if (p.id.starts_with("mission:")) return true;
        const QuestDef* def = book.find(p.id);
        if (def != nullptr && def->repeatable && def->cooldown_hours > 0) {
            return p.finished <= 0 || p.finished + int64_t(std::llround(def->cooldown_hours * 3600)) <= book.now_seconds();
        }
        return def != nullptr && (def->mission || def->repeatable);
    });
}

} // namespace

const std::string& QuestBook::object_name(const QuestStep& step, int index) {
    return index >= 0 && size_t(index) < step.spot_names.size() ? step.spot_names[size_t(index)] : step.target;
}

const std::string& QuestBook::object_look(const QuestStep& step, int index) {
    return index >= 0 && size_t(index) < step.spot_looks.size() ? step.spot_looks[size_t(index)] : step.look;
}

std::pair<std::string, int> QuestBook::object_needs(const QuestStep& step, int index) {
    if (index < 0 || size_t(index) >= step.spot_needs.size()) return {};
    return step.spot_needs[size_t(index)];
}

QuestEffects QuestBook::on_kill(std::vector<QuestProgress>& journal, const KillTags& tags, Vec3 at,
                                const std::function<int(std::string_view)>& held) const {
    QuestEffects effects;
    // What a step still needs, counting what this kill already gave.
    const auto short_of = [&](const std::string& item, int count) {
        const int given = int(std::count(effects.grant.begin(), effects.grant.end(), item));
        return (held ? held(item) : 0) + given < count;
    };
    for (QuestProgress& p : journal) {
        const QuestDef* def = p.done ? nullptr : find(p.id);
        if (def == nullptr || p.step >= int(def->steps.size())) continue;
        if (!here(def->steps[size_t(p.step)])) continue;
        // One of the guards of the spot it's on the way to: there (guards).
        if (guards(*def, p.step, tags, at)) advance(p, *def, effects);
        const int was = p.step;
        const QuestStep& step = def->steps[size_t(p.step)];
        // What the collect step after it wants from this one (the ledger its
        // boss carries, felled among his gang): given now, so the collect is
        // done as it starts (on_inventory).
        // (A veteran counts as two, and carries two of a step's drops:
        // admin report 380.)
        const int worth = std::max(1, tags.worth);
        for (int w = 0; w < worth; ++w) {
            if (const int c = drops_early(*def, was, tags, at);
                c >= 0 && short_of(def->steps[size_t(c)].target, def->steps[size_t(c)].count)) {
                effects.grant.push_back(def->steps[size_t(c)].target);
            }
        }
        if (matches(step, tags, at)) {
            p.count = std::min(step.count, p.count + worth);
            effects.changed = true;
            if (p.count >= step.count) {
                advance(p, *def, effects);
            } else {
                effects.notes.push_back({def->id, std::format("{}: {}/{}", step.text, p.count, step.count)});
            }
        } else if (step.kind == QuestStepKind::collect && target_matches(step.drop_from, tags) &&
                   in_area(step, tags, at)) {
            for (int w = 0; w < worth && short_of(step.target, step.count); ++w) effects.grant.push_back(step.target);
        } else if (step.kind == QuestStepKind::use && target_matches(step.drop_from, tags)) {
            // The first object not used yet still short of what it needs.
            for (int w = 0; w < worth; ++w) {
                for (size_t i = 0; i < step.spot_needs.size(); ++i) {
                    const auto& [item, count] = step.spot_needs[i];
                    if (item.empty() || object_used(p.count, int(i))) continue;
                    if (!short_of(item, count)) continue;
                    effects.grant.push_back(item);
                    break;
                }
            }
        } else if (early(*def, p.step, tags, at) && p.ahead < def->steps[size_t(p.step) + 1].count) {
            // The next step's (its boss before the gang): kept for it.
            p.ahead = std::min(def->steps[size_t(p.step) + 1].count, p.ahead + worth);
            effects.changed = true;
        }
    }
    tidy(journal, *this);
    return effects;
}

QuestEffects QuestBook::on_event(std::vector<QuestProgress>& journal, std::string_view name,
                                 std::string_view detail,
                                 const std::function<int(const QuestStep&)>& place_of) const {
    QuestEffects effects;
    for (QuestProgress& p : journal) {
        const QuestDef* def = p.done ? nullptr : find(p.id);
        if (def == nullptr || p.step >= int(def->steps.size())) continue;
        const QuestStep& step = def->steps[size_t(p.step)];
        if (step.kind != QuestStepKind::event || !same_ci(step.target, name) || !here(step)) continue;
        if (!step.detail.empty() && !detail_matches(step.detail, detail)) continue;
        if (step.each_place) {
            // Each place once (bug report 239): where it happened, the server says.
            const int place = place_of ? place_of(step) : -1;
            if (place < 0 || place >= 31) continue;
            if (object_used(p.count, place)) {
                effects.notes.push_back({def->id, std::format("{}: that one's done ({}/{})", step.text,
                                                              objects_used(p.count), step.count)});
                continue;
            }
            p.count |= int(1u << place);
        } else {
            ++p.count;
        }
        effects.changed = true;
        if (const int done = step_done(step, p.count); done >= step.count) {
            advance(p, *def, effects);
        } else {
            effects.notes.push_back({def->id, std::format("{}: {}/{}", step.text, done, step.count)});
        }
    }
    tidy(journal, *this);
    return effects;
}

QuestEffects QuestBook::on_position(std::vector<QuestProgress>& journal, Vec3 at, const Vec3* from) const {
    QuestEffects effects;
    for (QuestProgress& p : journal) {
        const QuestDef* def = p.done ? nullptr : find(p.id);
        while (def != nullptr && !p.done && p.step < int(def->steps.size())) {
            const QuestStep& step = def->steps[size_t(p.step)];
            if (step.kind == QuestStepKind::race && here(step)) {
                // The next checkpoint, passed on the way here (the start
                // only where the player is: a race starts from standing).
                const size_t next = size_t(std::max(0, p.count));
                if (next >= step.spots.size()) break;
                const Vec3 gate = step.spots[next];
                const double off = from != nullptr && next > 0 ? flat_distance_to_way(gate, *from, at)
                                                               : flat_distance(gate, at);
                if (off > step.radius) break;
                ++p.count;
                effects.changed = true;
                const std::string& name = step.text.empty() ? def->title : step.text;
                if (p.count >= int(step.spots.size())) {
                    effects.notes.push_back({def->id, name + ": finished!"});
                    advance(p, *def, effects);
                    continue;
                }
                effects.notes.push_back(
                    {def->id, p.count == 1 ? std::format("{}: go! {} to finish", name, say_seconds(step.time))
                                           : std::format("{}: checkpoint {}/{}", name, p.count - 1,
                                                         step.spots.size() - 1)});
                break;
            }
            if (step.kind != QuestStepKind::go_to || !step.where || !here(step) ||
                flat_distance(*step.where, at) > step.radius) {
                break;
            }
            advance(p, *def, effects);
        }
    }
    tidy(journal, *this);
    return effects;
}

QuestEffects QuestBook::on_apply(std::vector<QuestProgress>& journal, std::string_view id, std::string_view npc,
                                const KillTags* tags, Vec3 at, bool caught) const {
    QuestEffects effects;
    for (QuestProgress& p : journal) {
        if (p.done || p.id != id) continue;
        const QuestDef* def = find(p.id);
        if (def == nullptr || p.step >= int(def->steps.size())) break;
        const QuestStep& step = def->steps[size_t(p.step)];
        if (step.kind != QuestStepKind::apply || !here(step)) break;
        const bool fits = tags != nullptr ? !step.on.empty() && target_matches(step.on, *tags) && in_area(step, *tags, at)
                                          : !step.npc.empty() && same_ci(step.npc, npc);
        if (!fits) break;
        if (step.consume) effects.take.emplace_back(step.target, 1);
        if (caught && step.caught_chance > 0) {
            effects.changed = true;
            effects.notes.push_back({def->id, step.caught_text.empty() ? "You've been reported!" : step.caught_text});
            if (!step.caught_ambush.empty()) effects.ambushes.push_back({def->id, step.caught_ambush, false});
            break;
        }
        p.count = std::min(step.count, p.count + (tags != nullptr ? std::max(1, tags->worth) : 1));  // (a veteran's two)
        effects.changed = true;
        if (p.count >= step.count) {
            advance(p, *def, effects);
        } else {
            const std::string& text = step.text.empty() ? def->title : step.text;
            effects.notes.push_back({def->id, std::format("{}: {}/{}", text, p.count, step.count)});
        }
        break;
    }
    tidy(journal, *this);
    return effects;
}

bool QuestBook::emote_pleases(const QuestStep& step, int index, std::string_view emote) {
    if (index < 0 || index >= int(step.emotes.size())) return false;
    const auto& wanted = step.emotes[size_t(index)];
    return std::any_of(wanted.begin(), wanted.end(), [&](const std::string& e) { return same_ci(e, emote); });
}

QuestEffects QuestBook::on_emote(std::vector<QuestProgress>& journal, std::string_view npc,
                                 std::string_view emote) const {
    QuestEffects effects;
    for (QuestProgress& p : journal) {
        const QuestDef* def = p.done ? nullptr : find(p.id);
        if (def == nullptr || p.step >= int(def->steps.size())) continue;
        const QuestStep& step = def->steps[size_t(p.step)];
        if (step.kind != QuestStepKind::emote || !here(step)) continue;
        for (int i = 0; i < int(step.spot_names.size()); ++i) {
            if (!same_ci(step.spot_names[size_t(i)], npc) || object_used(p.count, i)) continue;
            const std::string& text = step.text.empty() ? def->title : step.text;
            if (!emote_pleases(step, i, emote)) {
                effects.notes.push_back({def->id, std::format("{}: /{} doesn't do it for {}", text, emote, npc)});
                break;
            }
            p.count |= int(1u << i);
            effects.changed = true;
            const int done = objects_used(p.count);
            if (done >= step.count) {
                advance(p, *def, effects);
            } else {
                effects.notes.push_back({def->id, std::format("{}: {} ({}/{})", text, npc, done, step.count)});
            }
            break;
        }
    }
    tidy(journal, *this);
    return effects;
}

QuestEffects QuestBook::tick(std::vector<QuestProgress>& journal, double now) const {
    QuestEffects effects;
    for (QuestProgress& p : journal) {
        const QuestDef* def = p.done ? nullptr : find(p.id);
        if (def == nullptr || p.step >= int(def->steps.size())) continue;
        const QuestStep& step = def->steps[size_t(p.step)];
        const int start = here(step) ? timer_start(*def, p.step) : -1;
        // A race's clock runs from its first checkpoint.
        const bool running = start >= 0 && (step.kind != QuestStepKind::race || p.count > 0);
        if (!running) {
            if (p.deadline != 0) {
                p.deadline = 0;
                effects.changed = true;
            }
            continue;
        }
        const QuestStep& timer = def->steps[size_t(start)];
        if (p.deadline == 0) {
            p.deadline = now + timer.time;
            effects.changed = true;
            continue;
        }
        if (now < p.deadline) continue;
        // Out of time.
        p.deadline = 0;
        p.count = 0;
        p.ahead = 0;
        effects.changed = true;
        if (!timer.timeout_ambush.empty()) effects.ambushes.push_back({def->id, timer.timeout_ambush, true});
        if (step.kind == QuestStepKind::race) {
            const std::string& name = step.text.empty() ? def->title : step.text;
            effects.notes.push_back({def->id, !timer.timeout_text.empty()
                                                  ? timer.timeout_text
                                                  : name + ": out of time. Back to the start to try again"});
            continue;
        }
        p.step = timeout_step(*def, start);
        const QuestStep& back = def->steps[size_t(p.step)];
        if (const int again = timer_start(*def, p.step); again >= 0) {
            p.deadline = now + def->steps[size_t(again)].time;  // back on a timed step: the clock starts over
        }
        effects.notes.push_back(
            {def->id, (!timer.timeout_text.empty() ? timer.timeout_text : def->title + ": out of time") + ". " +
                          (back.text.empty() ? std::string("Try again") : back.text)});
    }
    return effects;
}

int QuestBook::death_step(const QuestDef& def, int step) {
    if (step < 0 || step >= int(def.steps.size())) return -1;
    const QuestStep& s = def.steps[size_t(step)];
    if (s.death_step == quest_no_death_step) return -1;
    if (s.death_step >= 0) return s.death_step;
    if (s.kind == QuestStepKind::escort) return -1;  // (its person waits at the start again: on_escort)
    const int start = timer_start(def, step);
    int back = start >= 0 ? timeout_step(def, start) : !s.ambush.empty() ? step : -1;
    if (back < 0) return -1;
    back = springs_again(def, back);
    // (Back to the very step: nothing would start again, so its foes, count
    // and clock are left as they are.)
    return back == step ? -1 : back;
}

QuestEffects QuestBook::on_death(std::vector<QuestProgress>& journal) const {
    QuestEffects effects;
    for (QuestProgress& p : journal) {
        const QuestDef* def = p.done ? nullptr : find(p.id);
        if (def == nullptr || p.step >= int(def->steps.size()) || !here(def->steps[size_t(p.step)])) continue;
        const int back = death_step(*def, p.step);
        if (back < 0) continue;
        p.step = back;
        p.count = 0;
        p.ahead = 0;
        p.deadline = 0;
        effects.changed = true;
        effects.rewound.push_back(def->id);
        const QuestStep& to = def->steps[size_t(back)];
        effects.notes.push_back({def->id, def->title + ": you died. " + (to.text.empty() ? std::string("Try again") : to.text)});
    }
    return effects;
}

QuestEffects QuestBook::on_talk(std::vector<QuestProgress>& journal, std::string_view npc,
                                const std::function<int(const std::string&)>& held) const {
    QuestEffects effects;
    std::map<std::string, int> promised;  // items already handed over by this talk
    for (QuestProgress& p : journal) {
        const QuestDef* def = p.done ? nullptr : find(p.id);
        if (def == nullptr || p.step >= int(def->steps.size())) continue;
        const QuestStep& step = def->steps[size_t(p.step)];
        if (!same_ci(step.npc, npc) || !here(step)) continue;
        if (step.kind == QuestStepKind::talk_to) {
            if (!step.gives.empty()) effects.given.push_back(step.gives);
            advance(p, *def, effects);
        } else if (step.kind == QuestStepKind::deliver) {
            const int have = (held ? held(step.target) : 0) - promised[step.target];
            if (have >= step.count) {
                promised[step.target] += step.count;
                effects.take.emplace_back(step.target, step.count);
                if (!step.gives.empty()) effects.given.push_back(step.gives);
                advance(p, *def, effects);
            } else {
                effects.notes.push_back({def->id, std::format("{}: {}/{}", step.text, std::max(0, have), step.count)});
            }
        }
    }
    tidy(journal, *this);
    return effects;
}

QuestEffects QuestBook::on_inventory(std::vector<QuestProgress>& journal,
                                     const std::function<int(const std::string&)>& held) const {
    QuestEffects effects;
    for (QuestProgress& p : journal) {
        const QuestDef* def = p.done ? nullptr : find(p.id);
        while (def != nullptr && !p.done && p.step < int(def->steps.size())) {
            const QuestStep& step = def->steps[size_t(p.step)];
            if (step.kind != QuestStepKind::collect) break;
            const int have = held ? std::max(0, held(step.target)) : 0;
            if (have >= step.count) {
                advance(p, *def, effects);
                continue;
            }
            if (have != p.count) {
                if (have > p.count) {
                    effects.notes.push_back({def->id, std::format("{}: {}/{}", step.text, have, step.count)});
                }
                p.count = have;
                effects.changed = true;
            }
            break;
        }
    }
    tidy(journal, *this);
    return effects;
}

QuestEffects QuestBook::on_use(std::vector<QuestProgress>& journal, std::string_view id, int index, Vec3 at,
                               const std::function<int(std::string_view)>& held) const {
    QuestEffects effects;
    std::string used_object;  // the object used, if one was
    for (QuestProgress& p : journal) {
        if (p.done || p.id != id) continue;
        const QuestDef* def = find(p.id);
        if (def == nullptr || p.step >= int(def->steps.size())) break;
        const QuestStep& step = def->steps[size_t(p.step)];
        if (step.kind != QuestStepKind::use || !here(step) || index < 0 || index >= int(step.spots.size()) ||
            object_used(p.count, index)) {
            break;
        }
        const Vec3 spot = step.spots[size_t(index)];
        // Reach: across, and up or down when the object has a height: it
        // stands on the floor at or below that height (a cave's floor
        // slopes), so up to 10 m under it, but not a floor above.
        if (flat_distance(spot, at) > step.radius ||
            (step.spot_heights && (at.y > spot.y + 3 || at.y < spot.y - 10))) {
            break;
        }
        const auto [needs, needed] = object_needs(step, index);
        if (!needs.empty()) {
            if (held && held(needs) < needed) break;
            effects.take.emplace_back(needs, needed);
        }
        p.count |= int(1u << index);
        effects.changed = true;
        used_object = object_name(step, index);
        if (!step.gives.empty()) effects.grant.push_back(step.gives);
        const int used = objects_used(p.count);
        if (used >= step.count) {
            advance(p, *def, effects);
        } else {
            const std::string& text = step.text.empty() ? step.target : step.text;
            effects.notes.push_back({def->id, step.spot_names.empty()
                                                  ? std::format("{}: {}/{}", text, used, step.count)
                                                  : std::format("{}: {} ({}/{})", text, object_name(step, index),
                                                                used, step.count)});
        }
        break;
    }
    if (!used_object.empty()) {
        // Collections count it (an event slot: "use" of an object named so),
        // and one whose pieces come from such objects gives one.
        QuestEffects counted = on_event(journal, "use", used_object);
        effects.notes.insert(effects.notes.end(), counted.notes.begin(), counted.notes.end());
        effects.completed.insert(effects.completed.end(), counted.completed.begin(), counted.completed.end());
        effects.comms.insert(effects.comms.end(), counted.comms.begin(), counted.comms.end());
        effects.ambushes.insert(effects.ambushes.end(), counted.ambushes.begin(), counted.ambushes.end());
        const auto with_grants = [&](std::string_view item) {
            return (held ? held(item) : 0) + int(std::count(effects.grant.begin(), effects.grant.end(), item));
        };
        uint64_t salt = std::hash<std::string>{}(used_object) + uint64_t(index);
        for (const QuestProgress& p : journal) salt = salt * 31 + uint64_t(p.count) + (p.done ? 7 : 0);
        if (std::string piece = piece_for(used_object, journal, with_grants, salt); !piece.empty()) {
            effects.grant.push_back(std::move(piece));
        }
    }
    tidy(journal, *this);
    return effects;
}

int QuestBook::slots_done(const QuestDef& collection, const std::vector<QuestProgress>& journal) const {
    int done = 0;
    for (const std::string& slot : collection.slots) {
        const QuestProgress* p = find_progress(journal, slot);
        done += p != nullptr && p->done ? 1 : 0;
    }
    return done;
}

std::string QuestBook::missing_piece(std::string_view id, const std::vector<QuestProgress>& journal,
                                     const std::function<int(std::string_view)>& held, uint64_t salt) const {
    const QuestDef* def = find(id);
    if (def == nullptr || def->collection.empty()) return {};
    std::vector<const std::string*> missing;
    for (const std::string& slot_id : def->slots) {
        const QuestDef* slot = find(slot_id);
        if (slot == nullptr || slot->steps.empty() || slot->steps[0].kind != QuestStepKind::collect) continue;
        const QuestProgress* p = find_progress(journal, slot_id);
        if (p != nullptr && p->done) continue;
        const std::string& item = slot->steps[0].target;
        if (held && held(item) > 0) continue;
        missing.push_back(&item);
    }
    return missing.empty() ? std::string() : *missing[mix(salt) % missing.size()];
}

std::string QuestBook::piece_for(std::string_view object, const std::vector<QuestProgress>& journal,
                                 const std::function<int(std::string_view)>& held, uint64_t salt) const {
    std::vector<std::string> missing;
    for (const QuestDef& def : quests_) {
        if (def.pieces_from.empty() ||
            std::none_of(def.pieces_from.begin(), def.pieces_from.end(),
                         [&](const std::string& name) { return same_ci(name, object); })) {
            continue;
        }
        // Under way: its slots are in the journal, it isn't done.
        const QuestProgress* p = find_progress(journal, def.id);
        if ((p != nullptr && p->done) || def.slots.empty() || find_progress(journal, def.slots.front()) == nullptr) {
            continue;
        }
        for (const std::string& slot_id : def.slots) {
            const QuestDef* slot = find(slot_id);
            if (slot == nullptr || slot->steps.empty() || slot->steps[0].kind != QuestStepKind::collect) continue;
            const QuestProgress* sp = find_progress(journal, slot_id);
            if (sp == nullptr || sp->done) continue;
            const std::string& item = slot->steps[0].target;
            if (held && held(item) > 0) continue;
            missing.push_back(item);
        }
    }
    return missing.empty() ? std::string() : missing[mix(salt) % missing.size()];
}

QuestEffects QuestBook::settle(std::vector<QuestProgress>& journal, const QuestStandings* standings,
                               const std::vector<std::string>& done_too) const {
    QuestEffects effects;
    const auto done = [&](const std::string& id) {
        const QuestProgress* p = find_progress(journal, id);
        return (p != nullptr && p->done) || std::find(done_too.begin(), done_too.end(), id) != done_too.end();
    };
    // (A slot done can finish a collection that's another's slot: a few deep.)
    for (int pass = 0; pass < 8; ++pass) {
        bool changed = false;
        for (const QuestDef& def : quests_) {
            if (def.collection.empty() || done(def.id) || !requirements_met(def, journal, standings)) continue;
            for (const std::string& slot : def.slots) {
                if (find_progress(journal, slot) == nullptr) {
                    journal.push_back({slot, 0, 0, false});
                    changed = true;
                }
            }
        }
        for (size_t i = 0; i < journal.size(); ++i) {
            QuestProgress& p = journal[i];
            const QuestDef* def = p.done ? nullptr : find(p.id);
            if (def == nullptr || p.step >= int(def->steps.size())) continue;
            const QuestStep& step = def->steps[size_t(p.step)];
            if (step.kind == QuestStepKind::quest && done(step.target)) {
                advance(p, *def, effects);
                changed = true;
            }
        }
        for (const QuestDef& def : quests_) {
            if (def.collection.empty() || done(def.id) || find_progress(journal, def.slots.front()) == nullptr) continue;
            if (slots_done(def, journal) < int(def.slots.size())) continue;
            std::erase_if(journal, [&](const QuestProgress& p) { return p.id == def.id; });
            journal.push_back({def.id, 0, 0, true, 0, now_seconds()});
            effects.completed.push_back(def.id);
            effects.notes.push_back({def.id, "Collection complete: " + def.title});
            changed = true;
        }
        if (!changed) break;
        effects.changed = true;
    }
    return effects;
}

bool QuestBook::choosing(const QuestProgress& progress, const QuestDef& def) {
    return !progress.done && progress.step >= int(def.steps.size()) && !def.reward.choices.empty();
}

QuestEffects QuestBook::choose(std::vector<QuestProgress>& journal, std::string_view id, int index) const {
    QuestEffects effects;
    for (QuestProgress& p : journal) {
        if (p.done || p.id != id) continue;
        const QuestDef* def = find(p.id);
        if (def == nullptr || !choosing(p, *def) || index < 0 || index >= int(def->reward.choices.size())) break;
        p.done = true;
        p.finished = now_seconds();
        effects.changed = true;
        effects.completed.push_back(def->id);
        effects.chosen.emplace_back(def->id, def->reward.choices[size_t(index)]);
        effects.notes.push_back({def->id, "Quest complete: " + def->title});
        break;
    }
    tidy(journal, *this);
    return effects;
}

QuestEffects QuestBook::on_battle(std::vector<QuestProgress>& journal, bool space, bool won) const {
    QuestEffects effects;
    for (QuestProgress& p : journal) {
        const QuestDef* def = p.done ? nullptr : find(p.id);
        if (def == nullptr || p.step >= int(def->steps.size())) continue;
        const QuestStep& step = def->steps[size_t(p.step)];
        if (step.kind != QuestStepKind::battle || (step.target == "space") != space || (step.win && !won) ||
            !here(step)) {
            continue;
        }
        ++p.count;
        effects.changed = true;
        if (p.count >= step.count) {
            advance(p, *def, effects);
        } else {
            const std::string& text = step.text.empty() ? def->title : step.text;
            effects.notes.push_back({def->id, std::format("{}: {}/{}", text, p.count, step.count)});
        }
    }
    tidy(journal, *this);
    return effects;
}

QuestEffects QuestBook::skip(std::vector<QuestProgress>& journal, std::string_view id) const {
    QuestEffects effects;
    const auto it = std::find_if(journal.begin(), journal.end(),
                                 [&](const QuestProgress& p) { return !p.done && p.id == id; });
    const QuestDef* def = it != journal.end() ? find(it->id) : nullptr;
    if (def == nullptr || it->step >= int(def->steps.size()) ||
        def->steps[size_t(it->step)].kind != QuestStepKind::battle) {
        return effects;
    }
    const QuestStep& step = def->steps[size_t(it->step)];
    if (step.skip_to.empty()) {
        effects.notes.push_back({def->id, "Skipped: " + (step.text.empty() ? std::string("the battle") : step.text)});
        advance(*it, *def, effects);
        tidy(journal, *this);
        return effects;
    }
    // The other version, in its place: taken as if this one never was (they
    // usually exclude each other).
    const QuestDef* other = find(step.skip_to);
    std::vector<QuestProgress> without = journal;
    std::erase_if(without, [&](const QuestProgress& p) { return p.id == def->id; });
    if (other == nullptr || !can_accept(*other, without)) {
        effects.notes.push_back({def->id, "There's no other way through " + def->title + " for you now"});
        return effects;
    }
    journal = std::move(without);
    effects = accept(journal, *other);
    effects.notes.insert(effects.notes.begin(), {def->id, def->title + ": skipped, for " + other->title});
    return effects;
}

QuestEffects QuestBook::accept(std::vector<QuestProgress>& journal, const QuestDef& def) const {
    QuestEffects effects;
    std::erase_if(journal, [&](const QuestProgress& p) { return p.id == def.id; });  // a repeatable one's last run
    journal.push_back({def.id, 0, 0, false});
    effects.changed = true;
    effects.notes.push_back({def.id, "Quest accepted: " + def.title});
    effects.given = def.grants;
    if (!def.steps.empty() && !def.steps[0].comm.empty()) {
        effects.comms.push_back({def.id, def.steps[0].comm_from, def.steps[0].comm});
    }
    if (!def.steps.empty() && !def.steps[0].ambush.empty() && def.steps[0].kind != QuestStepKind::escort) {
        effects.ambushes.push_back({def.id, def.steps[0].ambush});
    }
    return effects;
}

int64_t QuestBook::now_seconds() const {
    if (clock_) return clock_();
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

int64_t QuestBook::cooldown_left(const QuestDef& def, const std::vector<QuestProgress>& journal) const {
    if (!def.repeatable || def.cooldown_hours <= 0) return 0;
    const QuestProgress* p = find_progress(journal, def.id);
    if (p == nullptr || !p->done || p->finished <= 0) return 0;
    const int64_t ready = p->finished + int64_t(std::llround(def.cooldown_hours * 3600));
    return std::max<int64_t>(0, ready - now_seconds());
}

QuestEffects QuestBook::on_escort(std::vector<QuestProgress>& journal, std::string_view id, EscortEvent event) const {
    QuestEffects effects;
    QuestProgress* p = find_progress(journal, id);
    const QuestDef* def = p != nullptr && !p->done ? find(p->id) : nullptr;
    if (def == nullptr || p->step >= int(def->steps.size())) return effects;
    const QuestStep& step = def->steps[size_t(p->step)];
    if (step.kind != QuestStepKind::escort || !here(step)) return effects;
    const std::string& text = step.text.empty() ? def->title : step.text;
    switch (event) {
    case EscortEvent::met:
        if (escort_following(*p)) break;
        p->count = 1;
        effects.changed = true;
        effects.notes.push_back({def->id, step.npc + " follows you. " + text});
        if (!step.ambush.empty()) effects.ambushes.push_back({def->id, step.ambush});
        break;
    case EscortEvent::arrived:
        if (!escort_following(*p)) break;
        advance(*p, *def, effects);
        break;
    case EscortEvent::killed:
    case EscortEvent::left:
        if (!escort_following(*p)) break;
        p->count = 0;
        effects.changed = true;
        effects.notes.push_back({def->id, (event == EscortEvent::killed ? step.npc + " was killed"
                                                                         : "You left " + step.npc + " behind") +
                                              ". They wait at the start again: " + text});
        break;
    }
    tidy(journal, *this);
    return effects;
}

int QuestBook::reset_park(std::vector<QuestProgress>& journal, std::string_view park) const {
    if (park.empty()) return 0;
    const auto before = journal.size();
    std::erase_if(journal, [&](const QuestProgress& p) {
        const QuestDef* def = p.id.starts_with("mission:") ? nullptr : find(p.id);
        return def != nullptr && same_ci(def->park, park);
    });
    return int(before - journal.size());
}

QuestEffects QuestBook::abandon(std::vector<QuestProgress>& journal, std::string_view id) const {
    QuestEffects effects;
    const auto before = journal.size();
    std::erase_if(journal, [&](const QuestProgress& p) { return p.id == id && !p.done; });
    if (journal.size() != before) {
        effects.changed = true;
        const QuestDef* def = find(id);
        effects.notes.push_back({std::string(id), "Quest abandoned: " + (def ? def->title : std::string(id))});
    }
    return effects;
}

} // namespace swbfo::core
