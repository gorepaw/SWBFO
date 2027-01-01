#include "swbfo/core/crafting.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>

namespace swbfo::core {

namespace {

constexpr std::array<std::string_view, resource_category_count> category_names{
    "mineral", "chemical", "gas", "flora", "water", "organic", "component", "energy"};
constexpr std::array<std::string_view, resource_category_count> category_labels{
    "Mineral", "Chemical", "Gas", "Flora", "Water", "Organic", "Component", "Energy"};

constexpr std::array<std::string_view, resource_stat_count> stat_names{
    "quality", "conductivity", "toughness", "malleability", "purity"};
constexpr std::array<std::string_view, resource_stat_count> stat_labels{
    "Quality", "Conductivity", "Toughness", "Malleability", "Purity"};

bool same(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

} // namespace

std::optional<ResourceCategory> resource_category_from_name(std::string_view name) {
    for (size_t i = 0; i < category_names.size(); ++i) {
        if (same(category_names[i], name)) return ResourceCategory(i);
    }
    if (same(name, "salvage")) return ResourceCategory::component;  // (its name until 2026-12-25)
    return std::nullopt;
}

std::string_view resource_category_name(ResourceCategory category) {
    const size_t i = size_t(category);
    return i < category_names.size() ? category_names[i] : "mineral";
}

std::string_view resource_category_label(ResourceCategory category) {
    const size_t i = size_t(category);
    return i < category_labels.size() ? category_labels[i] : "Mineral";
}

std::optional<ResourceStat> resource_stat_from_name(std::string_view name) {
    for (size_t i = 0; i < stat_names.size(); ++i) {
        if (same(stat_names[i], name)) return ResourceStat(i);
    }
    return std::nullopt;
}

std::string_view resource_stat_name(ResourceStat stat) {
    const size_t i = size_t(stat);
    return i < stat_names.size() ? stat_names[i] : "quality";
}

std::string_view resource_stat_label(ResourceStat stat) {
    const size_t i = size_t(stat);
    return i < stat_labels.size() ? stat_labels[i] : "Quality";
}

void CraftingBook::load_resources(const std::filesystem::path& path) {
    parse_resources(Ini::load(path), path.string(), path.parent_path());
}

void CraftingBook::load_schematics(const std::filesystem::path& path) {
    const Ini ini = Ini::load(path);
    for (const Ini::Section& s : ini.sections()) {
        if (!same(s.name, "catalog")) continue;
        const auto rel = s.get("Path");
        if (!rel) throw std::runtime_error(path.string() + ": [catalog] needs a Path");
        ItemCatalog catalog;
        catalog.load(path.parent_path() / *rel);
        parse_schematics(ini, path.string(), &catalog);
        return;
    }
    parse_schematics(ini, path.string());
}

std::string component_batch_id(std::string_view component, int quality) {
    const int q = std::clamp((std::clamp(quality, 0, 1000) + component_quality_step / 2) / component_quality_step *
                                 component_quality_step,
                             0, 1000);
    char num[8];
    std::snprintf(num, sizeof num, "%03d", q);
    return "cmp_" + std::string(component) + "_q" + num;
}

std::string_view component_of_batch(std::string_view id) {
    if (!id.starts_with("cmp_")) return {};
    const size_t q = id.rfind("_q");
    if (q == std::string_view::npos || q <= 4 || q + 2 >= id.size()) return {};
    const std::string_view num = id.substr(q + 2);
    if (!std::all_of(num.begin(), num.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) return {};
    return id.substr(4, q - 4);
}

int component_batch_quality(std::string_view id) {
    if (component_of_batch(id).empty()) return 0;
    return std::clamp(std::atoi(std::string(id.substr(id.rfind("_q") + 2)).c_str()), 0, 1000);
}

int component_quality(double material_score, int crafter_level, double grade_bonus, double unit_roll) {
    const double level = std::clamp(double(crafter_level - 1) / 99.0, 0.0, 1.0);
    const double skill = std::clamp(0.7 * level + std::max(0.0, grade_bonus), 0.0, 1.0);
    const double luck = 2.0 * std::clamp(unit_roll, 0.0, 1.0) - 1.0;
    return int(std::lround(std::clamp(1000.0 * std::clamp(material_score, 0.0, 1.0) + component_skill * skill +
                                          component_luck * luck,
                                      0.0, 1000.0)));
}

int ammo_yield(int base, double material_score) {
    return std::max(1, int(std::lround(double(base) * (0.8 + 0.4 * std::clamp(material_score, 0.0, 1.0)))));
}

void CraftingBook::parse_resources(const Ini& ini, const std::string& where, const std::filesystem::path& dir) {
    resources_.clear();
    classes_.clear();
    materials_.clear();
    types_.clear();
    components_.clear();
    material_types_.clear();
    spawn_rules_ = {};
    for (const Ini::Section& s : ini.sections()) {
        if (s.name.empty() && s.values.empty()) continue;
        if (same(s.name, "component")) {
            ComponentDef c;
            c.id = s.get("Id").value_or("");
            if (c.id.empty()) throw std::runtime_error(where + ": [component] missing Id");
            if (find_component(c.id) != nullptr) throw std::runtime_error(where + ": duplicate component " + c.id);
            c.name = s.get("Name").value_or(c.id);
            components_.push_back(std::move(c));
            continue;
        }
        if (same(s.name, "spawns")) {
            for (size_t c = 0; c < resource_category_count; ++c) {
                const std::string_view label = resource_category_label(ResourceCategory(c));
                spawn_rules_.counts[c] = std::clamp(int(s.number(label, 0)), 0, 12);
            }
            // (A creature's resources come from bodies, components from crafters.)
            spawn_rules_.counts[size_t(ResourceCategory::organic)] = 0;
            spawn_rules_.counts[size_t(ResourceCategory::component)] = 0;
            {
                std::stringstream parts(s.get("Ensure").value_or(""));
                for (std::string t; std::getline(parts, t, ',');) {
                    t.erase(0, t.find_first_not_of(" \t"));
                    t.erase(t.find_last_not_of(" \t") + 1);
                    if (!t.empty()) spawn_rules_.ensure.push_back(std::move(t));
                }
            }
            spawn_rules_.min_days = std::max(0.5, s.number("MinDays", spawn_rules_.min_days));
            spawn_rules_.max_days = std::max(spawn_rules_.min_days, s.number("MaxDays", spawn_rules_.max_days));
            if (const auto classes = s.get("Classes")) {
                const Ini file = Ini::load(dir / *classes);
                classes_ = parse_resource_classes(file, (dir / *classes).string());
                types_ = parse_resource_types(file, (dir / *classes).string());
            }
            continue;
        }
        if (!same(s.name, "resource")) {
            throw std::runtime_error(where + ": unknown section [" + s.name + "]");
        }
        ResourceDef def;
        def.id = s.get("Id").value_or("");
        if (def.id.empty()) throw std::runtime_error(where + ": [resource] missing Id");
        if (std::any_of(resources_.begin(), resources_.end(), [&](const ResourceDef& r) { return r.id == def.id; })) {
            throw std::runtime_error(where + ": duplicate resource " + def.id);
        }
        def.name = s.get("Name").value_or(def.id);
        const std::string cat_str = s.get("Category").value_or("mineral");
        const auto cat = resource_category_from_name(cat_str);
        if (!cat) throw std::runtime_error(where + " (" + def.id + "): unknown Category " + cat_str);
        def.category = *cat;
        def.profession = s.get("Profession").value_or(
            (def.category == ResourceCategory::organic || def.category == ResourceCategory::flora) ? "foraging"
            : def.category == ResourceCategory::component                                        ? "salvaging"
                                                                                                 : "surveying");
        // Its types (docs/MATERIALS.md): an old one's, what it fills now
        // ("hide_leathery", "metal_fasteners"), their parents too.
        std::istringstream types(s.get("Types").value_or(""));
        std::vector<std::string>& named = material_types_[def.id];
        for (std::string t; types >> t;) named.push_back(std::move(t));
        def.stats[size_t(ResourceStat::quality)] = std::clamp(int(s.number("Quality", 500)), 0, 1000);
        def.stats[size_t(ResourceStat::conductivity)] = std::clamp(int(s.number("Conductivity", 500)), 0, 1000);
        def.stats[size_t(ResourceStat::toughness)] = std::clamp(int(s.number("Toughness", 500)), 0, 1000);
        def.stats[size_t(ResourceStat::malleability)] = std::clamp(int(s.number("Malleability", 500)), 0, 1000);
        def.stats[size_t(ResourceStat::purity)] = std::clamp(int(s.number("Purity", 500)), 0, 1000);
        def.seed = uint32_t(std::max(1.0, s.number("Seed", double(resources_.size() + 1))));
        def.peak_x = s.number("PeakX", -3500.0);
        def.peak_z = s.number("PeakZ", -4800.0);
        def.radius = std::max(25.0, s.number("Radius", 350.0));
        const std::string legacy = s.get("Legacy").value_or("false");
        def.legacy = legacy == "true" || legacy == "1" || legacy == "yes";
        resources_.push_back(std::move(def));
    }
    // The classes' materials, and each component's batches (one a quality step).
    for (const ResourceClass& k : classes_) {
        materials_.push_back(resource_material(k));
        material_types_[k.id] = k.types;
    }
    for (const ComponentDef& c : components_) {
        for (int q = 0; q <= 1000; q += component_quality_step) {
            ResourceDef d;
            d.id = component_batch_id(c.id, q);
            d.name = c.name;
            d.category = ResourceCategory::component;
            d.profession = "crafting";
            d.stats.fill(q);
            d.seed = uint32_t(std::hash<std::string>{}(d.id)) | 1u;
            materials_.push_back(std::move(d));
        }
    }
    std::sort(materials_.begin(), materials_.end(), [](const ResourceDef& a, const ResourceDef& b) { return a.id < b.id; });
    index_types();
}

const ComponentDef* CraftingBook::find_component(std::string_view id) const {
    for (const ComponentDef& c : components_) {
        if (c.id == id) return &c;
    }
    return nullptr;
}

const ResourceDef* CraftingBook::creature_resource(std::string_view type, std::string_view planet) const {
    const ResourceClass* any = nullptr;
    for (const ResourceClass& k : classes_) {
        if (k.category != ResourceCategory::organic) continue;
        if (k.id != type && std::find(k.types.begin(), k.types.end(), type) == k.types.end()) continue;
        if (same(k.planet, planet)) return find_resource(k.id);
        if (any == nullptr) any = &k;
    }
    return any ? find_resource(any->id) : nullptr;
}

std::string CraftingBook::stands_for(std::string_view id) const {
    for (const ResourceDef& r : resources_) {
        if (r.id != id) continue;
        const auto it = material_types_.find(r.id);
        if (it != material_types_.end() && !it->second.empty()) return it->second.front();
    }
    return std::string(id);
}

std::vector<std::string> CraftingBook::resource_types(const ResourceDef& r) const {
    std::vector<std::string> out{std::string(resource_category_name(r.category))};
    const auto add = [&](std::string_view t) {
        if (t.empty() || resource_category_from_name(t)) return;  // (a branch named as a category is the category)
        if (std::find(out.begin(), out.end(), t) == out.end()) out.emplace_back(t);
    };
    const auto add_with_parents = [&](std::string_view t) {
        for (int depth = 0; depth < 16 && !t.empty(); ++depth) {
            add(t);
            const auto it = std::find_if(types_.begin(), types_.end(), [&](const ResourceType& b) { return b.id == t; });
            if (it == types_.end()) break;
            t = it->parent;
        }
    };
    add(r.id);
    add(r.class_id);
    if (const auto it = material_types_.find(r.material()); it != material_types_.end()) {
        for (const std::string& t : it->second) add_with_parents(t);
    }
    add(component_of_batch(r.id));
    return out;
}

std::vector<std::string> CraftingBook::recipe_types(const ResourceDef& r) const {
    // (resource_types runs from the category down the tree: the leaf last.)
    const std::vector<std::string> all = resource_types(r);
    std::vector<std::string> out;
    for (auto it = all.rbegin(); it != all.rend(); ++it) {
        const bool named = std::any_of(schematics_.begin(), schematics_.end(), [&](const SchematicDef& s) {
            return std::any_of(s.slots.begin(), s.slots.end(), [&](const SchematicSlot& sl) { return sl.type == *it; });
        });
        if (named && std::find(out.begin(), out.end(), *it) == out.end()) out.push_back(*it);
    }
    return out;
}

std::string CraftingBook::recipe_type_line(const ResourceDef& r) const {
    std::string line;
    for (const std::string& t : recipe_types(r)) line += (line.empty() ? "" : " / ") + type_label(t);
    return line.empty() ? std::string(resource_category_label(r.category)) : line;
}

bool CraftingBook::resource_has_type(const ResourceDef& r, std::string_view type) const {
    if (const auto cat = resource_category_from_name(type)) return r.category == *cat;
    const std::vector<std::string> types = resource_types(r);
    return std::find(types.begin(), types.end(), type) != types.end();
}

void CraftingBook::index_types() {
    type_categories_.clear();
    const auto index = [&](const ResourceDef& r) {
        for (const std::string& t : resource_types(r)) type_categories_.emplace(t, r.category);
    };
    for (const ResourceDef& r : resources_) index(r);
    for (const ResourceDef& r : materials_) index(r);
    for (const ComponentDef& c : components_) type_categories_.emplace(c.id, ResourceCategory::component);
}

bool CraftingBook::known_type(std::string_view type) const {
    return resource_category_from_name(type).has_value() || type_categories_.contains(std::string(type));
}

std::optional<ResourceCategory> CraftingBook::type_category(std::string_view type) const {
    if (const auto cat = resource_category_from_name(type)) return cat;
    if (const auto it = type_categories_.find(std::string(type)); it != type_categories_.end()) return it->second;
    return std::nullopt;
}

std::string CraftingBook::type_label(std::string_view type) const {
    if (const auto cat = resource_category_from_name(type)) return std::string(resource_category_label(*cat));
    if (const ComponentDef* c = find_component(type)) return c->name;
    for (const ResourceType& b : types_) {
        if (b.id == type) return b.name;
    }
    if (const ResourceDef* r = find_resource(type)) return r->name;
    return std::string(type);
}

namespace {

// A comma-separated list's names, trimmed.
std::vector<std::string> names_of(std::string_view list) {
    std::vector<std::string> out;
    std::stringstream parts{std::string(list)};
    for (std::string part; std::getline(parts, part, ',');) {
        part.erase(0, part.find_first_not_of(" \t"));
        part.erase(part.find_last_not_of(" \t") + 1);
        if (!part.empty()) out.push_back(part);
    }
    return out;
}

// A glob with '*' for any run of characters ("armor_ubese_*").
bool glob_match(std::string_view pattern, std::string_view text) {
    if (pattern.empty()) return text.empty();
    if (pattern.front() == '*') {
        for (size_t i = 0; i <= text.size(); ++i) {
            if (glob_match(pattern.substr(1), text.substr(i))) return true;
        }
        return false;
    }
    return !text.empty() && pattern.front() == text.front() && glob_match(pattern.substr(1), text.substr(1));
}

bool any_glob(const std::vector<std::string>& patterns, std::string_view text) {
    return std::any_of(patterns.begin(), patterns.end(), [&](const std::string& p) { return glob_match(p, text); });
}

} // namespace

bool item_takes_marks(const ItemDef& def) {
    return def.kind == ItemKind::weapon || def.kind == ItemKind::armor || def.kind == ItemKind::deflector_shield ||
           def.kind == ItemKind::ship_part || is_line_garb(def);  // (Doctor's and Force garb: docs/TAILORING.md)
}

ExperimentOdds raise_grade_odds(ExperimentOdds odds, int steps, bool gear) {
    for (int i = 0; i < steps; ++i) {
        odds = gear ? ExperimentOdds{0.0, odds.flawed, odds.standard + odds.fine, odds.exceptional}
                    : ExperimentOdds{0.0, odds.flawed, odds.standard, odds.fine + odds.exceptional};
    }
    return odds;
}

int craft_max_mark(int crafter_level, int above) {
    return std::clamp(crafter_level / 10 + std::max(0, above), 0, max_mark);
}

int mark_material_amount(int amount, int mark, double per_mark) {
    return int(std::ceil(double(amount) * (1.0 + std::max(0.0, per_mark) * double(clamp_mark(mark))) - 1e-9));
}

double focus_material_mult(int focus_pct, double scale) {
    return 1.0 + 9.0 * std::clamp(scale, 0.0, 1.0) * double(std::clamp(focus_pct, 0, 100)) / 100.0;
}

int craft_material_amount(int amount, int mark, int focus_pct, double per_mark, double focus_scale) {
    return int(std::ceil(double(mark_material_amount(amount, mark, per_mark)) * focus_material_mult(focus_pct, focus_scale) -
                         1e-9));
}

double craft_xp_material_mult(int64_t used, int64_t plain) {
    return plain > 0 && used > plain ? double(used) / double(plain) : 1.0;
}

int64_t mark_craft_xp(int64_t base_xp, int mark) {
    // (0.25 a Mk, the materials' own step, so experience per material holds
    // level with Mk: docs/XP_BALANCE.md, Crafting; 0.15 until 2026-12-22.)
    return int64_t(std::llround(double(base_xp) * (1.0 + 0.25 * double(clamp_mark(mark)))));
}

bool dye_values_ok(std::string_view dye) {
    if (dye.empty()) return true;
    size_t count = 0;
    for (size_t at = 0; at <= dye.size();) {
        const size_t amp = std::min(dye.find('&', at), dye.size());
        const std::string_view pair = dye.substr(at, amp - at);
        const size_t eq = pair.find('=');
        if (eq == std::string_view::npos || eq == 0 || eq + 1 == pair.size() || ++count > max_dye_values) return false;
        for (const char c : pair.substr(0, eq)) {
            if (!(std::islower(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c)) || c == '_' ||
                  c == '/')) {
                return false;
            }
        }
        const std::string_view index = pair.substr(eq + 1);
        if (index.size() > 3 || !std::all_of(index.begin(), index.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }) ||
            std::stoi(std::string(index)) > 255) {
            return false;
        }
        at = amp + 1;
    }
    return true;
}

void CraftingBook::parse_schematics(const Ini& ini, const std::string& where, const ItemCatalog* catalog) {
    schematics_.clear();
    // A schematic's common keys: [schematic]'s and [family]'s.
    const auto read_recipe = [&](const Ini::Section& s, SchematicDef& def) {
        def.group = s.get("Group").value_or("");
        def.profession = s.get("Profession").value_or("weaponsmith");
        def.required_level = std::clamp(int(s.number("RequiredLevel", 1)), 1, 100);
        def.blueprint = same(s.get("Blueprint").value_or("no"), "yes");
        def.output_count = std::max(1, int(s.number("OutputCount", 1)));
        def.base_xp = std::max<int64_t>(44, int64_t(s.number("BaseXP", 264)));  // (80 and 480 until 2026-12-22: x0.55)
        def.droid = s.get("Droid").value_or("");
        def.enhancement_slots = std::clamp(int(s.number("Enhancements", 1)), 0, def.droid.empty() ? 2 : 6);
        for (const auto& [k, v] : s.values) {
                if (same(k, "Slot")) {
                    std::istringstream fields(v);
                    std::string type;
                    int amount = 0;
                    if (!(fields >> type >> amount) || amount <= 0) {
                        throw std::runtime_error(where + " (" + def.id + "): bad Slot '" + v + "'");
                    }
                    // (A type nothing has would be a slot nothing fills.)
                    const auto cat = type_category(type);
                    if (!cat) throw std::runtime_error(where + " (" + def.id + "): unknown Slot type " + type);
                    if (const auto named = resource_category_from_name(type)) type = resource_category_name(*named);
                    def.slots.push_back({type, *cat, amount});
                } else if (same(k, "Weight")) {
                    std::istringstream fields(v);
                    std::string stat_str;
                    double w = 0;
                    if (!(fields >> stat_str >> w) || w < 0) {
                        throw std::runtime_error(where + " (" + def.id + "): bad Weight '" + v + "'");
                    }
                    const auto st = resource_stat_from_name(stat_str);
                    if (!st) throw std::runtime_error(where + " (" + def.id + "): unknown Weight stat " + stat_str);
                    def.weights.push_back({*st, w});
                }
            }
            if (def.slots.empty()) throw std::runtime_error(where + " (" + def.id + "): needs at least one Slot");
            if (def.weights.empty()) def.weights.push_back({ResourceStat::quality, 1.0});
    };
    std::vector<const Ini::Section*> families;
    for (const Ini::Section& s : ini.sections()) {
        if (s.name.empty() && s.values.empty()) continue;
        if (same(s.name, "catalog")) continue;  // (load_schematics')
        if (same(s.name, "family")) {
            if (catalog == nullptr) throw std::runtime_error(where + ": a [family] needs a [catalog]");
            families.push_back(&s);
        } else if (same(s.name, "schematic")) {
            SchematicDef def;
            def.id = s.get("Id").value_or("");
            if (def.id.empty()) throw std::runtime_error(where + ": [schematic] missing Id");
            if (find_schematic(def.id) != nullptr) throw std::runtime_error(where + ": duplicate schematic " + def.id);
            def.name = s.get("Name").value_or(def.id);
            def.output_item = s.get("Output").value_or("");
            def.component = s.get("Component").value_or("");
            if (!def.component.empty()) {
                if (!def.output_item.empty()) throw std::runtime_error(where + " (" + def.id + "): Output or Component, not both");
                if (find_component(def.component) == nullptr) {
                    throw std::runtime_error(where + " (" + def.id + "): unknown Component " + def.component);
                }
            } else if (def.output_item.empty()) {
                throw std::runtime_error(where + " (" + def.id + "): missing Output");
            }
            read_recipe(s, def);
            if (!def.component.empty()) def.enhancement_slots = 0;
            schematics_.push_back(std::move(def));
        } else {
            throw std::runtime_error(where + ": unknown section [" + s.name + "]");
        }
    }
    if (catalog == nullptr) return;

    // Each family's items, in catalog order; an item made already (by a
    // [schematic], or an earlier family) keeps that.
    std::set<std::string> made;
    for (const SchematicDef& def : schematics_) {
        if (def.component.empty()) made.insert(def.output_item);
    }
    for (const Ini::Section* f : families) {
        const std::string what = where + " ([family] " + f->get("Group").value_or("?") + ")";
        const auto kind = f->get("Kind");
        if (!kind) throw std::runtime_error(what + ": needs a Kind");
        const std::vector<std::string> archetypes = names_of(f->get("Archetype").value_or(""));
        const std::vector<std::string> classes = names_of(f->get("ArmorClass").value_or(""));
        const std::vector<std::string> item_slots = names_of(f->get("ItemSlot").value_or(""));
        const std::vector<std::string> match = names_of(f->get("Match").value_or(""));
        const std::vector<std::string> exclude = names_of(f->get("Exclude").value_or(""));
        const std::vector<std::string> factions = names_of(f->get("Faction").value_or("neutral"));
        const bool by_slot = same(f->get("ScaleBySlot").value_or("no"), "yes");
        // Some of a family behind blueprints (the exotic ones), by id glob.
        const std::vector<std::string> blueprint_match = names_of(f->get("BlueprintMatch").value_or(""));
        SchematicDef recipe;
        recipe.id = what;
        read_recipe(*f, recipe);
        size_t matched = 0;
        for (const ItemDef& item : catalog->all()) {
            if (item_kind_name(item.kind) != *kind || made.contains(item.id)) continue;
            if (!archetypes.empty() &&
                std::find(archetypes.begin(), archetypes.end(), weapon_archetype_info(item.archetype).id) ==
                    archetypes.end()) {
                continue;
            }
            if (!classes.empty() && std::find(classes.begin(), classes.end(), item.armor_class) == classes.end()) continue;
            if (!item_slots.empty() && std::find(item_slots.begin(), item_slots.end(), item.slot) == item_slots.end()) {
                continue;
            }
            if (!match.empty() && !any_glob(match, item.id)) continue;
            if (any_glob(exclude, item.id)) continue;
            if (std::find(factions.begin(), factions.end(), "any") == factions.end() &&
                std::find(factions.begin(), factions.end(), item.faction) == factions.end()) {
                continue;
            }
            SchematicDef def = recipe;
            def.id = "sch_" + item.id;
            if (any_glob(blueprint_match, item.id)) def.blueprint = true;
            if (find_schematic(def.id) != nullptr) throw std::runtime_error(what + ": duplicate schematic " + def.id);
            def.name = item.display_name.empty() ? item.id : item.display_name;
            def.output_item = item.id;
            if (by_slot && item.kind == ItemKind::armor) {
                // A piece costs its slot's share of a chest's (as its stats).
                const double scale = armor_slot_share(item.slot) / armor_slot_share("chest");
                for (SchematicSlot& sl : def.slots) sl.amount = std::max(1, int(std::lround(sl.amount * scale)));
                def.base_xp = std::max<int64_t>(44, int64_t(std::llround(double(def.base_xp) * std::max(0.4, scale))));
            }
            made.insert(item.id);
            schematics_.push_back(std::move(def));
            ++matched;
        }
        if (matched == 0) throw std::runtime_error(what + ": matches no catalog item");
    }
    // A schematic a blueprint item teaches is hidden until learned, whatever
    // its family says (docs/BLUEPRINT_SOURCES.md: the Architect's and Tailor's
    // style sets left what every crafter knows that way).
    std::set<std::string, std::less<>> taught;
    for (const ItemDef& item : catalog->all()) {
        if (item.teaches.empty() || item.teaches.starts_with(dye_learned_prefix)) continue;
        for (std::string& id : blueprint_teaches(item)) taught.insert(std::move(id));
    }
    for (SchematicDef& def : schematics_) {
        if (!def.component.empty()) continue;  // (a component's: no item)
        const ItemDef* out = catalog->find(def.output_item);
        if (out == nullptr) throw std::runtime_error(where + " (" + def.id + "): no catalog item " + def.output_item);
        def.marks = item_takes_marks(*out);
        // Gear rolls augment sockets and takes its augments afterwards
        // (docs/AUGMENTS.md): nothing is crafted into it.
        def.sockets = item_takes_sockets(*out);
        if (def.sockets) def.enhancement_slots = 0;
        def.quality = item_takes_quality(*out);
        if (taught.contains(def.id)) def.blueprint = true;
        if (out->basic) def.blueprint = false;  // anyone makes the basics (catalog [basic])
    }
}

const ResourceDef* CraftingBook::find_resource(std::string_view id) const {
    for (const ResourceDef& r : resources_) {
        if (r.id == id) return &r;
    }
    const auto m = std::lower_bound(materials_.begin(), materials_.end(), id,
                                    [](const ResourceDef& r, std::string_view want) { return r.id < want; });
    if (m != materials_.end() && m->id == id) return &*m;
    return ResourceRegistry::shared().find(id);
}

const SchematicDef* CraftingBook::find_schematic(std::string_view id) const {
    for (const SchematicDef& s : schematics_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

std::vector<const ResourceDef*> CraftingBook::terrain_resources() const {
    std::vector<const ResourceDef*> out;
    for (const ResourceDef& r : resources_) {
        if (r.category != ResourceCategory::organic && r.category != ResourceCategory::component) {
            out.push_back(&r);
        }
    }
    return out;
}

std::pair<const ResourceDef*, double> CraftingBook::best_resource_at(ResourceCategory category, double x, double z) const {
    const std::vector<const ResourceDef*> terrain = terrain_resources();
    return core::best_resource_at(terrain, category, x, z);
}

ScanResult CraftingBook::scan_terrain(ResourceCategory category, double x, double z, double radius, int grid_n) const {
    const std::vector<const ResourceDef*> terrain = terrain_resources();
    return scan_resources(terrain, category, x, z, radius, grid_n);
}

std::vector<std::string> CraftingBook::auto_fill(const SchematicDef& schematic, std::span<const MaterialStack> vault,
                                                 AutoFillMode mode, int mark, int focus_pct) const {
    std::vector<std::string> chosen(schematic.slots.size());
    std::vector<std::pair<std::string, int64_t>> available;
    available.reserve(vault.size());
    for (const MaterialStack& st : vault) {
        if (st.amount > 0) available.emplace_back(st.resource_id, st.amount);
    }
    const auto avail_of = [&](std::string_view id) -> int64_t {
        for (const auto& [rid, amt] : available) {
            if (rid == id) return amt;
        }
        return 0;
    };
    const auto consume = [&](std::string_view id, int64_t amt) {
        for (auto& [rid, cur] : available) {
            if (rid == id) {
                cur = std::max<int64_t>(0, cur - amt);
                return;
            }
        }
    };
    const auto score_of = [&](const ResourceDef& r, int64_t stock) {
        if (mode == AutoFillMode::cheapest) {
            // Prefer abundant lower-quality materials to save high-grade stock.
            return double(stock) * 0.01 - double(r.stats[size_t(ResourceStat::quality)]) * 0.001;
        }
        if (mode == AutoFillMode::best_quality) {
            return double(r.stats[size_t(ResourceStat::quality)]);
        }
        double total = 0.0, wsum = 0.0;
        for (const StatWeight& w : schematic.weights) {
            total += double(r.stats[size_t(w.stat)]) * w.weight;
            wsum += w.weight;
        }
        return wsum > 0.0 ? total / wsum : double(r.stats[size_t(ResourceStat::quality)]);
    };

    // What the vault holds, whatever it is: resources.ini's, a class's material
    // (what extraction and harvesters give since resources became classes) or
    // a spawn the registry knows of.
    std::vector<const ResourceDef*> candidates;
    for (const auto& [rid, amt] : available) {
        if (const ResourceDef* r = find_resource(rid)) candidates.push_back(r);
    }

    for (size_t i = 0; i < schematic.slots.size(); ++i) {
        const SchematicSlot& slot = schematic.slots[i];
        const int amount = craft_material_amount(slot.amount, mark, focus_pct);
        const ResourceDef* best = nullptr;
        double best_score = -1e18;
        for (const ResourceDef* rp : candidates) {
            const ResourceDef& r = *rp;
            if (!resource_has_type(r, slot.type)) continue;
            const int64_t stock = avail_of(r.id);
            if (stock < amount) continue;
            const double sc = score_of(r, stock);
            if (sc > best_score) {
                best_score = sc;
                best = &r;
            }
        }
        if (best != nullptr) {
            chosen[i] = best->id;
            consume(best->id, amount);
        }
    }
    return chosen;
}

ExperimentOdds CraftingBook::grade_odds(double material_score, int crafter_level, int enhancement_count,
                                        int focus_pct, double grade_bonus, double exceptional_mult, bool gear) {
    // Where the roll centers, from Flawed (0) to Exceptional (3), spread
    // around it as a bell: a fresh crafter on average materials makes mostly
    // Standard; a master on great ones, two modules and full focus mostly
    // Exceptional.
    const double t = std::clamp(double(crafter_level - 1) / 99.0, 0.0, 1.0);
    const double score = std::clamp(material_score, 0.0, 1.0);
    const double focus = double(std::clamp(focus_pct, 0, 100)) / 100.0;
    const double center = 0.3 + 1.2 * score + 0.6 * t + (gear ? 0.0 : 0.2 * std::clamp(enhancement_count, 0, 2)) +
                          0.8 * focus + std::max(0.0, grade_bonus);  // crafting perks' Experimentation
    constexpr double spread = 0.75;
    if (gear) {
        // Gear (docs/AUGMENTS.md): Exceptional its own small roll, focus's
        // share of it the root of what focus costs (fewer per material than
        // plain crafts); the rest the bell over Flawed, Standard and Fine.
        const double q = 0.7 * score + 0.3 * t + std::max(0.0, grade_bonus);
        const double ex = std::min(gear_exceptional_most, (gear_exceptional_base + gear_exceptional_step * q) *
                                                              std::max(1.0, exceptional_mult) *
                                                              std::sqrt(focus_material_mult(focus_pct)));
        const double c = std::min(center, gear_center_cap);
        std::array<double, 3> w{};
        double total = 0.0;
        for (size_t k = 0; k < w.size(); ++k) {
            const double d = double(k) - c;
            w[k] = std::exp(-d * d / (2.0 * spread * spread));
            total += w[k];
        }
        return {w[0] / total * (1.0 - ex), w[1] / total * (1.0 - ex), w[2] / total * (1.0 - ex), ex};
    }
    std::array<double, 4> w{};
    double total = 0.0;
    for (size_t k = 0; k < w.size(); ++k) {
        const double d = double(k) - center;
        w[k] = std::exp(-d * d / (2.0 * spread * spread));
        total += w[k];
    }
    ExperimentOdds odds{w[0] / total, w[1] / total, w[2] / total, w[3] / total};
    if (exceptional_mult > 1.0 && odds.exceptional < 1.0) {
        // More Exceptional, the rest in proportion.
        const double ex = std::min(1.0, odds.exceptional * exceptional_mult);
        const double rest = (1.0 - ex) / (1.0 - odds.exceptional);
        odds = {odds.flawed * rest, odds.standard * rest, odds.fine * rest, ex};
    }
    return odds;
}

CraftPreview CraftingBook::preview_craft(const SchematicDef& schematic, std::span<const std::string> resource_ids,
                                         int enhancement_count, int crafter_level, uint8_t focus_pct,
                                         double grade_bonus, double exceptional_mult, double focus_scale,
                                         double socket_extra) const {
    double weighted_sum = 0.0;
    double weight_total = 0.0;
    for (size_t i = 0; i < schematic.slots.size(); ++i) {
        const std::string& rid = i < resource_ids.size() ? resource_ids[i] : std::string();
        const ResourceDef* r = rid.empty() ? nullptr : find_resource(rid);
        double slot_score = 500.0;
        if (r != nullptr) {
            double num = 0.0, den = 0.0;
            for (const StatWeight& w : schematic.weights) {
                num += double(r->stats[size_t(w.stat)]) * w.weight;
                den += w.weight;
            }
            slot_score = den > 0.0 ? num / den : double(r->stats[size_t(ResourceStat::quality)]);
        }
        const double amt_w = double(std::max(1, schematic.slots[i].amount)) *
                             (schematic.slots[i].category == ResourceCategory::component ? component_slot_weight : 1.0);
        weighted_sum += (slot_score / 1000.0) * amt_w;
        weight_total += amt_w;
    }
    CraftPreview out;
    out.material_score = weight_total > 0.0 ? weighted_sum / weight_total : 0.5;
    out.material_mult = focus_material_mult(focus_pct, focus_scale);
    // Gear, and a droid (docs/COMPANIONS.md, 2: its grade and sockets are gear's).
    const bool gear = schematic.sockets || !schematic.droid.empty();
    out.odds = grade_odds(out.material_score, crafter_level, enhancement_count, focus_pct, grade_bonus, exceptional_mult,
                          gear || schematic.quality);
    if (gear) out.sockets = socket_odds(focus_pct, socket_extra);
    return out;
}

ItemGrade CraftingBook::roll_craft_grade(const CraftPreview& preview, double unit_roll) {
    // The best grade on the lowest rolls.
    const double r = std::clamp(unit_roll, 0.0, 0.999999);
    const ExperimentOdds& o = preview.odds;
    if (r < o.exceptional) return ItemGrade::exceptional;
    if (r < o.exceptional + o.fine) return ItemGrade::fine;
    if (r < o.exceptional + o.fine + o.standard) return ItemGrade::standard;
    return ItemGrade::flawed;
}

namespace {

// The words of an id or name, lowercased ("junk_bantha_fur": junk, bantha, fur).
std::vector<std::string> salvage_words(std::string_view text) {
    std::vector<std::string> out;
    std::string w;
    for (const char c : text) {
        if (std::isalnum(static_cast<unsigned char>(c))) {
            w += char(std::tolower(static_cast<unsigned char>(c)));
        } else if (!w.empty()) {
            out.push_back(std::move(w));
            w.clear();
        }
    }
    if (!w.empty()) out.push_back(std::move(w));
    return out;
}

// Whether one of the words is one of these, or its plural.
bool has_word(const std::vector<std::string>& words, std::initializer_list<std::string_view> wanted) {
    for (const std::string& w : words) {
        for (const std::string_view k : wanted) {
            if (w == k || (w.size() == k.size() + 1 && w.back() == 's' && w.starts_with(k)) ||
                (w.size() == k.size() + 2 && w.ends_with("es") && w.starts_with(k))) {
                return true;
            }
        }
    }
    return false;
}

using Parts = std::vector<SalvagePart>;

// A junk item by the words of its name (or id): a creature's part, scrap, or paper.
std::optional<Parts> junk_parts(const std::vector<std::string>& w) {
    using R = SalvageRole;
    if (has_word(w, {"fur", "pelt", "wool", "fleece", "mane"})) return Parts{{R::fur, 1}};
    if (has_word(w, {"scale", "shell", "carapace", "chitin", "pincer", "stinger"})) return Parts{{R::shell, 1}};
    if (has_word(w, {"hide", "membrane", "wing", "feather", "plume", "silk", "skin", "leather"})) {
        return Parts{{R::hide, 1}};
    }
    if (has_word(w, {"bone", "tusk", "horn", "claw", "fang", "tooth", "talon", "skull", "spine", "quill", "pearl",
                     "trophy", "totem", "charm", "talisman"})) {
        return Parts{{R::bone, 1}};
    }
    if (has_word(w, {"meat", "haunch", "ration"})) return Parts{{R::meat, 1}};
    if (has_word(w, {"leaflet", "scroll", "ledger", "scrip", "contract", "tally"})) return Parts{};
    if (has_word(w, {"datapad", "cylinder"})) return Parts{{R::circuit, 1}};
    if (has_word(w, {"blaster", "actuator"})) return Parts{{R::alloy, 2}};
    if (has_word(w, {"ore", "key", "medal", "pin", "badge", "insignia", "tag", "token", "trinket", "sigil", "fragment",
                     "scrap"})) {
        return Parts{{R::alloy, 1}};
    }
    return std::nullopt;
}

}  // namespace

std::vector<SalvagePart> salvage_parts(const ItemDef& def) {
    using R = SalvageRole;
    using A = WeaponArchetype;
    if (def.id == "rescue_beacon" || item_unsellable(def)) return {};
    const std::vector<std::string> name = salvage_words(def.display_name);
    const std::vector<std::string> id = salvage_words(def.id);
    std::vector<std::string> both = name;
    both.insert(both.end(), id.begin(), id.end());
    switch (def.kind) {
    case ItemKind::junk:
        // Its name first: "Tough Eopie Hide" is hide whatever its id says.
        if (auto p = junk_parts(name)) return *p;
        if (auto p = junk_parts(id)) return *p;
        return {{R::alloy, 1}};
    case ItemKind::supply:
        if (!def.teaches.empty()) return {};  // a blueprint
        if (has_word(both, {"companion"})) return {{R::alloy, 2}, {R::circuit, 2}, {R::power_cell, 1}};
        if (has_word(both, {"repair"})) {
            return has_word(both, {"advanced"}) ? Parts{{R::alloy, 1}, {R::circuit, 1}} : Parts{{R::alloy, 1}};
        }
        if (has_word(both, {"camp", "barricade", "cover"})) {
            return has_word(both, {"furniture", "seating"}) ? Parts{{R::alloy, 1}} : Parts{{R::alloy, 2}};
        }
        if (has_word(both, {"binoculars", "electrobinoculars", "scope", "positioning", "bookchip"})) {
            return {{R::circuit, 1}};
        }
        if (has_word(both, {"aqualung"})) return {{R::alloy, 1}};
        if (has_word(both, {"steak", "stew"})) return {{R::meat, 2}};
        if (has_word(both, {"ration", "pie", "pastry", "cake", "paste", "egg", "meat"})) return {{R::meat, 1}};
        return {};  // drinks, one-use medicine, sprays: nothing to get back
    case ItemKind::weapon:
        switch (def.archetype) {
        case A::medpack:  // tactical gear, carried and refilled like grenades
        case A::grenade:
        case A::placed:
        case A::utility:
        case A::gadget: return {{R::alloy, 1}};
        case A::jump_pack: return {{R::alloy, 1}, {R::circuit, 1}};
        case A::pistol:
        case A::scatter_pistol: return {{R::power_cell, 1}, {R::alloy, 1}};
        case A::carbine_burst: return {{R::barrel, 1}, {R::alloy, 1}};
        case A::melee:
        case A::melee_2h: return {{R::vibro, 1}, {R::alloy, 1}};
        case A::beam:
        case A::flamer: return {{R::power_cell, 1}, {R::alloy, 1}};
        case A::heavy_launcher:
        case A::beam_cannon: return {{R::circuit, 1}, {R::alloy, 2}};
        default: return {{R::barrel, 1}, {R::stock, 1}, {R::alloy, 1}};  // rifles, scatterguns, snipers
        }
    case ItemKind::armor: {
        // Its set's material (docs/MATERIALS.md, Recipes), and fasteners.
        const auto set = [&](std::string_view s) { return def.id.starts_with("armor_" + std::string(s) + "_"); };
        const R part = set("padded") || set("marauder_nomad") || set("marauder_raider") || set("marauder_warlord") ? R::padding
                       : set("bone") || set("tantel")                                                             ? R::bone_segment
                       : set("chitin")                                                                             ? R::shell_segment
                       : set("mabari")                                                                             ? R::cloth
                       : set("ris") || set("composite")                                                            ? R::composite
                                                                                                                   : R::plate;
        if (def.armor_class == "light") return {{part, 1}};
        if (def.armor_class == "heavy") return {{part, 2}, {R::alloy, 1}};
        return {{part, 1}, {R::alloy, 1}};
    }
    case ItemKind::deflector_shield: return {{R::circuit, 1}};
    case ItemKind::clothing: return {{R::cloth, 1}};
    case ItemKind::jewelry:
    case ItemKind::instrument: return {{R::alloy, 1}};
    case ItemKind::enhancement: return {{R::circuit, 1}};
    case ItemKind::vehicle: return {{R::alloy, 3}, {R::circuit, 1}, {R::power_cell, 1}};
    case ItemKind::ship_part: return {{R::alloy, 1}, {R::circuit, 1}};
    default: return {};  // quest items, ammo, Sabacc cards, deeds, decor (and item_unsellable's)
    }
}

std::string_view salvage_role_material(SalvageRole role) {
    static constexpr std::array<std::string_view, 17> ids{
        "hide_leathery", "bone_mammal",   "meat_wild",       "metal_fasteners", "electronics_module", "blaster_power_handler",
        "hide_wooly",    "hide_scaley",   "blaster_barrel",  "weapon_stock",    "vibro_unit",         "armor_plate",
        "composite_plate", "bone_segment", "shell_segment",  "hide_padding",    "synthetic_cloth"};
    return size_t(role) < ids.size() ? ids[size_t(role)] : "metal_fasteners";
}

bool salvage_role_organic(SalvageRole role) {
    return role == SalvageRole::hide || role == SalvageRole::bone || role == SalvageRole::meat || role == SalvageRole::fur ||
           role == SalvageRole::shell;
}

int salvage_quality(std::optional<ItemGrade> grade) {
    if (!grade || *grade <= ItemGrade::flawed) return 300;
    return *grade == ItemGrade::standard ? 500 : *grade == ItemGrade::fine ? 650 : *grade == ItemGrade::exceptional ? 800 : 900;
}

bool salvage_junk(const ItemDef& def, ItemGrade instance_grade) {
    if (def.kind != ItemKind::junk) return false;
    const std::optional<ItemGrade> g = shown_grade(def, instance_grade);
    if (g && *g > ItemGrade::flawed) return false;
    return salvageable(def);
}

CraftingBook::SalvageResult CraftingBook::salvage_yield(const ItemDef& def, int salvaging_level, double yield_bonus,
                                                       std::optional<ItemGrade> grade, std::string_view planet) const {
    SalvageResult res;
    const std::vector<SalvagePart> parts = salvage_parts(def);
    if (parts.empty()) return res;
    const double mult = (1.0 + std::clamp(double(salvaging_level - 1) / 99.0, 0.0, 1.0) * 0.75) * (1.0 + std::max(0.0, yield_bonus));
    // (Junk has no grade: 300. Anything else ungraded: Standard's.)
    const int quality = salvage_quality(grade ? grade : def.kind == ItemKind::junk ? std::optional<ItemGrade>{} : ItemGrade::standard);
    // Each role's component batch or creature resource (docs/MATERIALS.md);
    // without them (a test's book), the old resource, else the first of its category.
    const auto resource_for = [&](SalvageRole role) -> const ResourceDef* {
        const std::string_view material = salvage_role_material(role);
        if (salvage_role_organic(role)) {
            if (const ResourceDef* r = creature_resource(material, planet)) return r;
        } else if (find_component(material) != nullptr) {
            return find_resource(component_batch_id(material, quality));
        }
        const bool organic = salvage_role_organic(role) || role == SalvageRole::padding || role == SalvageRole::cloth;
        const std::string_view want = role == SalvageRole::bone || role == SalvageRole::shell ? "org_creature_bone"
                                      : role == SalvageRole::meat                          ? "org_desert_meat"
                                      : organic                                            ? "org_tatooine_hide"
                                      : role == SalvageRole::circuit                       ? "salv_electronics"
                                      : role == SalvageRole::power_cell                    ? "salv_power_cell"
                                                                                           : "salv_refined_alloy";
        const ResourceCategory cat = organic ? ResourceCategory::organic : ResourceCategory::component;
        const ResourceDef* first = nullptr;
        for (const ResourceDef& r : resources_) {
            if (r.id == want) return &r;
            if (first == nullptr && r.category == cat) first = &r;
        }
        return first;
    };
    for (const SalvagePart& p : parts) {
        const ResourceDef* r = resource_for(p.role);
        if (r == nullptr) continue;
        const int64_t qty = std::max<int64_t>(1, std::llround(double(p.amount) * mult));
        const auto have = std::find_if(res.materials.begin(), res.materials.end(),
                                       [&](const MaterialStack& m) { return m.resource_id == r->id; });
        if (have != res.materials.end()) {
            have->amount += qty;
        } else {
            res.materials.push_back({r->id, qty});
        }
    }
    if (!res.materials.empty()) res.xp = def.kind == ItemKind::junk ? 80 : 144;
    return res;
}

std::vector<std::string> grandfathered_schematics(const ItemCatalog& catalog, const CraftingBook& book,
                                                  std::span<const std::string> known,
                                                  const std::function<int(std::string_view)>& level_of) {
    std::vector<std::string> out;
    for (const ItemDef& bp : catalog.all()) {
        if (!bp.grandfather) continue;
        for (const std::string& id : blueprint_teaches(bp)) {
            const SchematicDef* s = book.find_schematic(id);
            if (s == nullptr || std::find(known.begin(), known.end(), id) != known.end() ||
                std::find(out.begin(), out.end(), id) != out.end()) {
                continue;
            }
            // (0: no experience in it, so it wasn't theirs to make.)
            const int level = level_of(s->profession);
            if (level > 0 && level >= s->required_level) out.push_back(id);
        }
    }
    return out;
}

int64_t material_amount(std::span<const MaterialStack> vault, std::string_view resource_id) {
    for (const MaterialStack& m : vault) {
        if (m.resource_id == resource_id) return m.amount;
    }
    return 0;
}

void add_material(std::vector<MaterialStack>& vault, std::string_view resource_id, int64_t delta) {
    if (resource_id.empty() || delta == 0) return;
    for (size_t i = 0; i < vault.size(); ++i) {
        if (vault[i].resource_id == resource_id) {
            vault[i].amount += delta;
            if (vault[i].amount <= 0) {
                vault.erase(vault.begin() + ptrdiff_t(i));
            }
            return;
        }
    }
    if (delta > 0) {
        vault.push_back({std::string(resource_id), delta});
    }
}

std::string_view station_for(std::string_view profession) {
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 9> stations{{
        {"weaponsmith", "weapon"},  {"droid_engineer", "weapon"}, {"shipwright", "structure"},
        {"armorsmith", "clothing"}, {"tailor", "clothing"},       {"chef", "food"},
        {"doctor", "food"},         {"bio_engineer", "food"},     {"architect", "structure"},
    }};
    for (const auto& [prof, kind] : stations) {
        if (prof == profession) return kind;
    }
    return "general";
}

bool station_makes(std::string_view station_kind, std::string_view profession) {
    if (station_kind == "general") return true;
    const std::string_view wanted = station_for(profession);
    return wanted == "general" || wanted == station_kind;
}

std::string_view station_name(std::string_view station_kind) {
    if (station_kind == "weapon") return "Weapon & Droid Crafting Station";
    if (station_kind == "clothing") return "Armor & Clothing Crafting Station";
    if (station_kind == "food") return "Food & Chemical Crafting Station";
    if (station_kind == "structure") return "Structure & Machinery Crafting Station";
    return "crafting station";
}

} // namespace swbfo::core
