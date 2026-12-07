#include "swg/decor_export.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <map>
#include <ostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "swg/manifest.h"
#include "swg/object_template.h"
#include "swg/static_mesh.h"
#include "swg/gltf_assets.h"
#include "swg/string_table.h"
#include "swg/structure_export.h"
#include "swbfo/core/items.h"

namespace swbfo::swg {

namespace {

constexpr std::string_view furniture_prefix = "object/tangible/furniture/";

// What a piece of a style costs at a city quartermaster (credits; docs/
// HOUSING.md, Where decor comes from). ASSUMPTION: a starting point, to
// tune with swbfo_balance: plain and cheap pieces a few missions' credits,
// the elegant, Imperial and Jedi ones more, the Legacy rewards' most.
int64_t style_cost(const std::string& style) {
    static const std::map<std::string, int64_t> costs = {
        {"cheap", 150},  {"plain", 250},     {"all", 400},       {"decorative", 400}, {"tatooine", 400},
        {"city", 500},   {"modern", 700},    {"technical", 700}, {"elegant", 900},    {"space", 900},
        {"imperial", 1200}, {"jedi", 1500}, {"ep3_rewards", 2000}};
    const auto it = costs.find(style);
    return it == costs.end() ? 400 : it->second;
}

// A string table's text, read once.
class Strings {
public:
    explicit Strings(TreLibrary& library) : library_(library) {}
    std::string get(const std::string& table, const std::string& key) {
        if (table.empty() || key.empty()) return {};
        auto it = tables_.find(table);
        if (it == tables_.end()) {
            StringTable t;
            const std::string path = "string/en/" + table + ".stf";
            try {
                if (library_.contains(path)) t = parse_string_table(library_.read(path));
            } catch (const std::exception&) {
            }
            it = tables_.emplace(table, std::move(t)).first;
        }
        const auto found = it->second.find(key);
        return found == it->second.end() ? std::string() : found->second;
    }

private:
    TreLibrary& library_;
    std::map<std::string, StringTable> tables_;
};

// One line of an ini value: no line breaks, spaces collapsed.
std::string one_line(std::string text) {
    for (char& c : text) {
        if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    }
    std::string out;
    for (const char c : text) {
        if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// "bed_lg_s1" -> "Bed Lg S1" (for a piece its string table doesn't name).
std::string title_of(const std::string& stem) {
    std::string out;
    bool up = true;
    for (const char c : stem) {
        if (c == '_') {
            out += ' ';
            up = true;
        } else {
            out += up ? char(std::toupper(static_cast<unsigned char>(c))) : c;
            up = false;
        }
    }
    return out;
}

} // namespace

size_t write_decor_catalog(TreLibrary& library, const std::filesystem::path& out_ini, std::ostream& log) {
    ObjectTemplates templates(library);
    Strings strings(library);
    std::vector<std::string> paths;
    for (const std::string& path : library.paths()) {
        if (!path.starts_with(furniture_prefix) || !path.ends_with(".iff")) continue;
        const std::string rest = path.substr(furniture_prefix.size());
        const size_t slash = rest.find('/');
        const std::string style = slash == std::string::npos ? "" : rest.substr(0, slash);
        const std::string file = rest.substr(slash == std::string::npos ? 0 : slash + 1);
        if (!file.starts_with("shared_") || style == "base" || file == "shared_furniture_base.iff") continue;
        if (file.find('/') != std::string::npos) continue;
        paths.push_back(path);
    }
    std::sort(paths.begin(), paths.end());
    std::ostringstream out;
    out << "; SWBFO - decor: Galaxies' furniture (docs/HOUSING.md, Part 2: Decor)\n"
           ";\n"
           "; Written by `swgtool decor-catalog <dir of .tre> game/items/decor.ini`\n"
           "; from the furniture templates (object/tangible/furniture/): don't edit by\n"
           "; hand. Read with the item catalog (swg_catalog.ini's [include]). Each\n"
           "; [item] is decor (Kind = decor): placed in a house by its owner or an\n"
           "; admin, it only looks (the look-only exception, with bodysuits). A\n"
           "; Container holds that many items (a storage chest). Names and\n"
           "; descriptions are Galaxies' (string/en/frn_n, frn_d). CostCredits: a city\n"
           "; quartermaster's price by style (ASSUMPTION, to tune). Models:\n"
           "; `swgtool export-decor` (tools/assets/rebuild_imported_assets.py).\n";
    std::set<std::string> ids;
    std::map<std::string, int> named;
    size_t written = 0;
    for (const std::string& path : paths) {
        try {
            const SharedObjectTemplate& t = templates.shared(path);
            if (t.appearance.empty()) {
                log << "skipping " << path << ": no appearance\n";
                continue;
            }
            // Only what draws: a hologram's or a wind chime's animated look
            // (a particle or skeletal appearance) isn't a mesh export_decor
            // can write.
            if (const std::string ext = std::filesystem::path(t.appearance).extension().string();
                ext != ".apt" && ext != ".msh" && ext != ".lod" && ext != ".cmp") {
                log << "skipping " << path << ": its look is a " << ext << "\n";
                continue;
            }
            if (load_static_appearance(library, t.appearance).parts.empty()) {
                log << "skipping " << path << ": its look has no mesh\n";
                continue;
            }
            const std::string rest = path.substr(furniture_prefix.size());
            const size_t slash = rest.find('/');
            const std::string style = slash == std::string::npos ? "misc" : rest.substr(0, slash);
            std::string stem = rest.substr(slash == std::string::npos ? 0 : slash + 1);
            stem = stem.substr(std::string("shared_").size());
            stem = stem.substr(0, stem.size() - 4);
            std::string short_stem = stem;
            if (short_stem.starts_with("frn_")) short_stem = short_stem.substr(4);
            if (short_stem.starts_with(style + "_")) short_stem = short_stem.substr(style.size() + 1);
            std::string id = "decor_" + style + "_" + short_stem;
            for (int n = 2; ids.contains(id); ++n) id = std::format("decor_{}_{}_{}", style, short_stem, n);
            ids.insert(id);
            std::string name = one_line(strings.get(t.name_table, t.name_key));
            if (name.empty()) name = title_of(short_stem);
            // Galaxies reuses names (two Large Beds): the later ones numbered.
            if (const int seen = ++named[name]; seen > 1) name += std::format(" (Style {})", seen);
            std::string description = one_line(strings.get(t.description_table, t.description_key));
            const bool storage = t.container_type == 2 && t.container_volume > 0;
            if (description.empty()) {
                description = storage ? "Storage furniture: placed in a house, it holds items."
                                      : "Furniture: placed in a house, it only looks.";
            }
            int64_t cost = style_cost(style);
            if (storage) cost += cost / 2;
            out << "\n[item]\n";
            out << "Id = " << id << "\n";
            out << "Name = " << name << "\n";
            out << "Description = " << description << "\n";
            out << "Kind = decor\n";
            out << "Template = " << path << "\n";
            out << "; Style = " << style << "\n";
            if (storage) out << "Container = " << t.container_volume << "\n";
            out << "CostCredits = " << cost << "\n";
            out << "SellValue = " << std::max<int64_t>(1, cost / 10) << "\n";
            ++written;
        } catch (const std::exception& error) {
            log << "skipping " << path << ": " << error.what() << "\n";
        }
    }
    std::ofstream(out_ini, std::ios::binary) << out.str();
    log << std::format("{} decor items written to {}\n", written, out_ini.string());
    return written;
}

size_t export_decor(TreLibrary& library, const std::filesystem::path& catalog_ini,
                    const std::filesystem::path& out_dir, std::ostream& log) {
    core::ItemCatalog catalog;
    catalog.load(catalog_ini);
    std::filesystem::create_directories(out_dir / "models");
    size_t done = 0, failed = 0;
    for (const core::ItemDef& def : catalog.all()) {
        if (def.kind != core::ItemKind::decor || def.swg_template.empty()) continue;
        const std::string template_name = normalize_path(def.swg_template);
        try {
            if (!library.contains(template_name)) throw std::runtime_error("no " + template_name);
            std::ostringstream quiet;
            if (!export_alone(library, template_name, out_dir, def.id, quiet)) {
                // export_city's reason ("  not placed: ..."), for the log.
                std::istringstream lines(quiet.str());
                std::string line, why = "nothing placed";
                while (std::getline(lines, line)) {
                    line.erase(0, line.find_first_not_of(' '));
                    if (line.starts_with("appearance/") && line.find(" solid (") == std::string::npos) {
                        why = line;  // the model's own error
                        break;
                    }
                    if (line.find("not placed") != std::string::npos) why = line;
                }
                throw std::runtime_error(why);
            }
            ++done;
        } catch (const std::exception& error) {
            log << std::format("{}: FAILED: {}\n", def.id, error.what());
            ++failed;
        }
    }
    log << std::format("{} decor pieces exported to {} ({} failed)\n", done, out_dir.string(), failed);
    return done;
}

} // namespace swbfo::swg
