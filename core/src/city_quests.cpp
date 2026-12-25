// Player-made city quests (docs/HOUSING.md, H12): what one is, the checks
// on a written one, its journal quest, and the store's text.

#include "swbfo/core/city_quests.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>

#include "swbfo/core/cities.h"
#include "swbfo/core/name_rules.h"

namespace swbfo::core {

std::string_view city_quest_step_kind_name(CityQuestStepKind kind) {
    switch (kind) {
    case CityQuestStepKind::bring: return "bring";
    case CityQuestStepKind::kill: return "kill";
    case CityQuestStepKind::go_to: return "go_to";
    case CityQuestStepKind::visit: return "visit";
    case CityQuestStepKind::craft: return "craft";
    }
    return "go_to";
}

std::string city_quest_id(uint64_t id) { return std::format("{}{}", city_quest_prefix, id); }

uint64_t city_quest_number(std::string_view quest_id) {
    if (!quest_id.starts_with(city_quest_prefix)) return 0;
    const std::string_view digits = quest_id.substr(city_quest_prefix.size());
    uint64_t out = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), out);
    return error == std::errc{} && end == digits.data() + digits.size() ? out : 0;
}

std::string city_reputation_key(uint64_t city) { return std::format("city:{}", city); }

std::string city_quest_terminal_name(uint64_t id) { return std::format("City Quest Terminal #{}", id); }

int city_quest_open(const CityQuest& quest) { return std::max(0, quest.times - int(quest.takers.size())); }

std::string city_quest_problem(const CityQuest& quest) {
    if (quest.title.empty()) return "Give the quest a title.";
    if (quest.title.size() > city_quest_title_max) {
        return std::format("A quest's title is at most {} characters.", city_quest_title_max);
    }
    if (quest.text.size() > city_quest_text_max) {
        return std::format("A quest's words are at most {} characters.", city_quest_text_max);
    }
    if (offensive_text(quest.title) || offensive_text(quest.text)) return "That isn't allowed: quests can't be offensive.";
    if (quest.steps.empty()) return "A quest has at least one step.";
    if (quest.steps.size() > city_quest_steps_max) return std::format("A quest has at most {} steps.", city_quest_steps_max);
    for (const CityQuestStep& step : quest.steps) {
        switch (step.kind) {
        case CityQuestStepKind::bring:
            if (step.target.empty()) return "Choose what to bring.";
            if (step.count < 1 || step.count > city_quest_bring_max) {
                return std::format("Bring 1 to {} of something.", city_quest_bring_max);
            }
            break;
        case CityQuestStepKind::kill:
            if (step.target.empty()) return "Choose what to hunt.";
            if (step.count < 1 || step.count > city_quest_kill_max) return std::format("Hunt 1 to {}.", city_quest_kill_max);
            break;
        case CityQuestStepKind::go_to:
            if (!step.where) return "Mark where to go.";
            if (step.radius < city_quest_go_radius_min || step.radius > city_quest_go_radius_max) {
                return std::format("A place is {} to {} m across.", int(city_quest_go_radius_min),
                                   int(city_quest_go_radius_max));
            }
            break;
        case CityQuestStepKind::visit:
            if (step.target.empty() || !step.where) return "Choose a villager to visit.";
            break;
        case CityQuestStepKind::craft:
            if (step.target.empty()) return "Choose what to craft.";
            if (step.count < 1 || step.count > city_quest_craft_max) return std::format("Craft 1 to {}.", city_quest_craft_max);
            break;
        default: return "That isn't a quest step.";
        }
    }
    if (quest.times < 1 || quest.times > city_quest_times_max) {
        return std::format("A quest is done 1 to {} times.", city_quest_times_max);
    }
    if (quest.credits < 0 || quest.credits > city_quest_credits_max) {
        return std::format("A quest pays at most {} credits a time.", city_quest_credits_max);
    }
    if (quest.items.size() > city_quest_items_max) return std::format("A quest gives at most {} items.", city_quest_items_max);
    if (int(quest.items.size()) > quest.times) return "A quest gives at most one item each time it's done.";
    if (quest.tier < int(RepTier::neutral) || quest.tier > int(RepTier::exalted)) return "Ask for Neutral standing or better.";
    return {};
}

QuestDef city_quest_def(const CityQuest& quest) {
    QuestDef def;
    def.id = city_quest_id(quest.id);
    def.title = quest.title;
    def.giver = quest.author_name;
    def.summary = quest.text;
    def.planet = quest.planet;
    def.mission = true;
    def.level = 1;
    def.line = "city";
    def.reward.credits = quest.credits;
    for (const CityQuestStep& s : quest.steps) {
        QuestStep step;
        step.planet = quest.planet;
        step.count = std::max(1, s.count);
        switch (s.kind) {
        case CityQuestStepKind::bring:
            step.kind = QuestStepKind::deliver;
            step.target = s.target;
            step.npc = city_quest_terminal_name(quest.id);
            step.where = quest.terminal;
            step.radius = 5;
            step.text = std::format("Bring {}{} to a City Quest Terminal in {}", s.label,
                                    step.count > 1 ? std::format(" x{}", step.count) : "", quest.city_name);
            break;
        case CityQuestStepKind::kill:
            step.kind = QuestStepKind::kill;
            step.target = s.target;
            if (s.where) {
                step.where = s.where;
                step.radius = s.radius > 0 ? s.radius : city_quest_kill_area;
            }
            step.text = std::format("Kill {}", s.label);
            break;
        case CityQuestStepKind::go_to:
            step.kind = QuestStepKind::go_to;
            step.where = s.where;
            step.radius = s.radius;
            step.count = 1;
            step.text = s.label.empty() ? std::string("Go to the marked place") : "Go to " + s.label;
            break;
        case CityQuestStepKind::visit:
            step.kind = QuestStepKind::go_to;
            step.where = s.where;
            step.radius = city_quest_visit_radius;
            step.count = 1;
            step.text = std::format("Visit {} in {}", s.label.empty() ? s.target : s.label, quest.city_name);
            break;
        case CityQuestStepKind::craft:
            step.kind = QuestStepKind::event;
            step.target = "craft";
            step.detail = s.target;
            step.text = std::format("Craft {}", s.label);
            break;
        }
        def.steps.push_back(std::move(step));
    }
    def.done_text = std::format("City quest complete. {} has been told.", quest.author_name);
    return def;
}

// --- The store's text ---

namespace {

constexpr char field_sep = '\x1f';
constexpr char record_sep = '\x1e';
constexpr char part_sep = '\x1d';   // between a list's entries (steps, items)
constexpr char piece_sep = '\x1c';  // between an entry's fields

std::string clean(std::string_view text, size_t most) { return clean_appeal_text(text, most); }

std::vector<std::string_view> split_on(std::string_view text, char sep) {
    std::vector<std::string_view> out;
    size_t from = 0;
    while (true) {
        const size_t cut = text.find(sep, from);
        out.push_back(text.substr(from, cut == std::string_view::npos ? std::string_view::npos : cut - from));
        if (cut == std::string_view::npos) break;
        from = cut + 1;
    }
    return out;
}

int64_t to_i64(std::string_view s) {
    int64_t out = 0;
    std::from_chars(s.data(), s.data() + s.size(), out);
    return out;
}
uint64_t to_u64(std::string_view s) {
    uint64_t out = 0;
    std::from_chars(s.data(), s.data() + s.size(), out);
    return out;
}
double to_f64(std::string_view s) {
    double out = 0;
    std::from_chars(s.data(), s.data() + s.size(), out);
    return out;
}

std::string ids_text(const std::vector<uint64_t>& ids) {
    std::string out;
    for (const uint64_t id : ids) out += (out.empty() ? "" : ",") + std::to_string(id);
    return out;
}
std::vector<uint64_t> parse_ids(std::string_view text) {
    std::vector<uint64_t> out;
    if (text.empty()) return out;
    for (const std::string_view s : split_on(text, ',')) {
        if (const uint64_t id = to_u64(s); id != 0) out.push_back(id);
    }
    return out;
}

} // namespace

std::string city_quests_text(const std::vector<CityQuest>& quests) {
    std::string out;
    for (const CityQuest& q : quests) {
        std::string steps;
        for (const CityQuestStep& s : q.steps) {
            if (!steps.empty()) steps += part_sep;
            steps += std::format("{}{}{}{}{}{}{}{}{}{}{}{}{}{}{}", int(s.kind), piece_sep, clean(s.target, 80), piece_sep,
                                 clean(s.label, 80), piece_sep, s.count, piece_sep, s.where ? 1 : 0, piece_sep,
                                 s.where ? s.where->x : 0.0, piece_sep, s.where ? s.where->z : 0.0, piece_sep, s.radius);
        }
        std::string items;
        for (const ItemInstance& i : q.items) {
            if (!items.empty()) items += part_sep;
            items += std::format("{}{}{}{}{}{}{}{}{}{}{}{}{}", i.id, piece_sep, clean(i.def_id, 80), piece_sep, int(i.grade),
                                 piece_sep, i.quantity, piece_sep, clean(i.custom_name, 80), piece_sep,
                                 clean(i.color_json, 4000), piece_sep, i.mark);
        }
        out += std::format("{}{}{}{}{}{}{}{}{}{}{}{}", q.id, field_sep, q.city, field_sep, clean(q.planet, 40), field_sep,
                           clean(q.city_name, 40), field_sep, q.author, field_sep, clean(q.author_name, 40), field_sep);
        out += std::format("{}{}{}{}{}{}{}{}", q.terminal.x, field_sep, q.terminal.y, field_sep, q.terminal.z, field_sep,
                           clean(q.title, city_quest_title_max), field_sep);
        out += clean(q.text, city_quest_text_max);
        out += field_sep;
        out += steps;
        out += field_sep;
        out += std::format("{}{}", q.credits, field_sep);
        out += items;
        out += field_sep;
        out += std::format("{}{}{}{}{}{}{}{}{}", q.times, field_sep, q.tier, field_sep, q.posted_at, field_sep,
                           ids_text(q.takers), field_sep, ids_text(q.finished));
        out += record_sep;
    }
    return out;
}

std::vector<CityQuest> parse_city_quests(std::string_view text) {
    std::vector<CityQuest> out;
    for (const std::string_view record : split_on(text, record_sep)) {
        if (record.empty()) continue;
        const std::vector<std::string_view> f = split_on(record, field_sep);
        if (f.size() != 19) continue;
        CityQuest q;
        q.id = to_u64(f[0]);
        q.city = to_u64(f[1]);
        q.planet = f[2];
        q.city_name = f[3];
        q.author = to_u64(f[4]);
        q.author_name = f[5];
        q.terminal = {to_f64(f[6]), to_f64(f[7]), to_f64(f[8])};
        q.title = f[9];
        q.text = f[10];
        if (!f[11].empty()) {
            for (const std::string_view part : split_on(f[11], part_sep)) {
                const std::vector<std::string_view> p = split_on(part, piece_sep);
                if (p.size() != 8) continue;
                CityQuestStep s;
                s.kind = CityQuestStepKind(std::clamp<int64_t>(to_i64(p[0]), 0, city_quest_step_kinds - 1));
                s.target = p[1];
                s.label = p[2];
                s.count = int(std::clamp<int64_t>(to_i64(p[3]), 1, 1000));
                if (p[4] == "1") s.where = Vec3{to_f64(p[5]), 0, to_f64(p[6])};
                s.radius = to_f64(p[7]);
                q.steps.push_back(std::move(s));
            }
        }
        q.credits = std::clamp<int64_t>(to_i64(f[12]), 0, city_quest_credits_max);
        if (!f[13].empty()) {
            for (const std::string_view part : split_on(f[13], part_sep)) {
                const std::vector<std::string_view> p = split_on(part, piece_sep);
                if (p.size() != 7) continue;
                ItemInstance i;
                i.id = to_u64(p[0]);
                i.owner_id = q.author;
                i.def_id = p[1];
                i.grade = clamp_grade(int(to_i64(p[2])));
                i.quantity = int(std::clamp<int64_t>(to_i64(p[3]), 1, 65535));
                i.custom_name = p[4];
                i.color_json = p[5].empty() ? std::string("{}") : std::string(p[5]);
                i.mark = clamp_mark(int(to_i64(p[6])));
                if (!i.def_id.empty()) q.items.push_back(std::move(i));
            }
        }
        q.times = int(std::clamp<int64_t>(to_i64(f[14]), 0, city_quest_times_max));
        q.tier = int(std::clamp<int64_t>(to_i64(f[15]), int(RepTier::neutral), int(RepTier::exalted)));
        q.posted_at = to_i64(f[16]);
        q.takers = parse_ids(f[17]);
        q.finished = parse_ids(f[18]);
        if (q.id == 0 || q.city == 0) continue;
        out.push_back(std::move(q));
    }
    return out;
}

} // namespace swbfo::core
