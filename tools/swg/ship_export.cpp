#include "swg/ship_export.h"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>

#include "swg/datatable.h"
#include "swg/gltf.h"
#include "swg/gltf_assets.h"
#include "swg/iff.h"
#include "swg/object_template.h"
#include "swg/static_mesh.h"

namespace swbfo::swg {

const std::vector<ShipExportEntry>& galaxies_player_ships() {
    // Hutt and Black Sun ships come in looks (_s01.._s04, the same frame
    // painted and plated differently): the first of each.
    static const std::vector<ShipExportEntry> ships = {
        // Starters
        {"swg_ship_z95", "player_z95"},
        {"swg_ship_tie_in", "player_tie_in"},
        {"swg_ship_hutt_light", "player_hutt_light_s01"},
        {"swg_ship_blacksun_light", "player_blacksun_light_s01"},
        // Neutral medium and heavy
        {"swg_ship_hutt_medium", "player_hutt_medium_s01"},
        {"swg_ship_blacksun_medium", "player_blacksun_medium_s01"},
        {"swg_ship_hutt_heavy", "player_hutt_heavy_s01"},
        {"swg_ship_blacksun_heavy", "player_blacksun_heavy_s01"},
        // Faction
        {"swg_ship_bwing", "player_bwing"},
        {"swg_ship_tieaggressor", "player_tieaggressor"},
        {"swg_ship_tieoppressor", "player_tieoppressor"},
        {"swg_ship_tieadvanced", "player_tieadvanced"},
        // Upgraded
        {"swg_ship_advanced_xwing", "player_advanced_xwing"},
        {"swg_ship_advanced_z95", "player_advanced_z95"},
        {"swg_ship_ywing_longprobe", "player_ywing_longprobe"},
        {"swg_ship_tiefighter_modified", "player_tiefighter_modified"},
        {"swg_ship_tieadvanced_modified", "player_tieadvanced_modified"},
        {"swg_ship_tieinterceptor_imperial_guard", "player_tieinterceptor_imperial_guard"},
        // Freighters
        {"swg_ship_yt1300", "player_yt1300"},
        {"swg_ship_decimator", "player_decimator"},
        {"swg_ship_firespray", "player_firespray"},
        {"swg_ship_ykl37r", "player_ykl37r"},
        {"swg_ship_sorosuub_space_yacht", "player_sorosuub_space_yacht"},
        {"swg_ship_y8_mining_ship", "player_y8_mining_ship"},
        {"swg_ship_hutt_turret_ship", "player_hutt_turret_ship"},
    };
    return ships;
}

namespace {

Hardpoint read_hardpoint(const IffNode& hpnt) {
    IffReader r(hpnt.data);
    Hardpoint hp;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 4; ++column) hp.transform.at(row, column) = r.f32();
    }
    hp.name = r.cstring();
    return hp;
}

// Every hardpoint an appearance file names, wherever it keeps them: a level
// of detail list (DTLA) keeps its own in its APPR form, a mesh (MESH) its.
void collect_hardpoints(const IffNode& node, int depth, std::vector<Hardpoint>& out) {
    if (depth > 6) return;
    for (const IffNode& c : node.children) {
        if (c.form && c.tag == "HPTS") {
            for (const IffNode* hpnt : c.children_with("HPNT")) out.push_back(read_hardpoint(*hpnt));
        } else if (c.form && (c.tag == "APPR" || (depth < 2) || std::isdigit(uint8_t(c.tag[0])))) {
            collect_hardpoints(c, depth + 1, out);
        }
    }
}

// An appearance's hardpoints, following redirects (APT) to the file that
// holds them, and a level of detail list's highest detail mesh's too.
std::vector<Hardpoint> appearance_hardpoints(TreLibrary& library, std::string path, int depth = 0) {
    std::vector<Hardpoint> out;
    if (depth > 6 || !library.contains(path)) return out;
    const std::vector<uint8_t> bytes = library.read(path);
    const IffNode root = parse_iff_root(bytes);
    if (root.tag == "APT ") {
        for (const IffNode& version : root.children) {
            if (const IffNode* name = version.form ? version.child("NAME") : nullptr) {
                return appearance_hardpoints(library, IffReader(name->data).cstring(), depth + 1);
            }
        }
        return out;
    }
    if (root.tag == "DTLA") {
        collect_hardpoints(root, 0, out);
        const std::string child = lod_highest_detail(bytes);
        const std::string child_path = child.starts_with("appearance/") ? child : "appearance/" + child;
        std::vector<Hardpoint> more = appearance_hardpoints(library, child_path, depth + 1);
        for (Hardpoint& hp : more) {
            const bool known = std::any_of(out.begin(), out.end(), [&](const Hardpoint& h) { return h.name == hp.name; });
            if (!known) out.push_back(std::move(hp));
        }
        return out;
    }
    if (root.tag == "MESH") {
        return parse_static_mesh(bytes).hardpoints;
    }
    return out;
}

// A template parameter's file name (cockpitFilename, interiorLayoutFileName):
// "<name>\0", then 1 if this template sets it, then the name. Follows DERV
// to the template it derives from where this one doesn't set it.
std::string template_file_param(TreLibrary& library, const std::string& path, const std::string& param,
                                int depth = 0) {
    if (depth > 8 || !library.contains(path)) return {};
    const std::vector<uint8_t> bytes = library.read(path);
    const std::string text(bytes.begin(), bytes.end());
    const std::string key = param + std::string(1, '\0');
    for (size_t at = text.find(key); at != std::string::npos; at = text.find(key, at + 1)) {
        const size_t flag = at + key.size();
        if (flag + 1 >= text.size() || text[flag] != 1) continue;
        const size_t end = text.find('\0', flag + 1);
        if (end == std::string::npos) continue;
        const std::string value = text.substr(flag + 1, end - flag - 1);
        if (!value.empty()) return value;
    }
    // The template it derives from: FORM DERV's XXXX, a path.
    const size_t derv = text.find("DERV");
    if (derv != std::string::npos) {
        const size_t obj = text.find("object/", derv);
        if (obj != std::string::npos && obj < derv + 64) {
            const size_t end = text.find('\0', obj);
            if (end != std::string::npos) {
                return template_file_param(library, text.substr(obj, end - obj), param, depth + 1);
            }
        }
    }
    return {};
}

// The appearance a chassis table's piece name stands for ("z95_engine_s01"):
// its attachment template's (object/tangible/ship/attachment/<kind>/
// shared_<name>.iff), else an appearance file of that name.
std::optional<std::string> piece_path(TreLibrary& library, ObjectTemplates& templates, const std::string& name) {
    static std::map<std::string, std::string> attachments;  // name -> template
    if (attachments.empty()) {
        const std::string prefix = "object/tangible/ship/attachment/";
        for (const std::string& p : library.paths()) {
            if (!p.starts_with(prefix) || !p.ends_with(".iff")) continue;
            std::string stem = std::filesystem::path(p).stem().string();
            if (stem.starts_with("shared_")) attachments.emplace(stem.substr(7), p);
        }
        attachments.emplace("", "");
    }
    if (const auto it = attachments.find(name); it != attachments.end() && !it->second.empty()) {
        const std::string& appearance = templates.shared(it->second).appearance;
        if (!appearance.empty() && library.contains(appearance)) return appearance;
    }
    for (const std::string& p : {"appearance/" + name + ".apt", "appearance/lod/" + name + ".lod",
                                 "appearance/" + name + ".lod", "appearance/mesh/" + name + ".msh",
                                 "appearance/mesh/" + name + "_l0.msh"}) {
        if (library.contains(p)) return p;
    }
    return std::nullopt;
}

void transform_mesh(StaticMesh& mesh, const Mat4& m) {
    for (StaticMesh::Part& part : mesh.parts) {
        for (Vec3& p : part.positions) p = transform_point(m, p);
        for (Vec3& n : part.normals) n = normalized(transform_point(m, n) - transform_point(m, Vec3{}));
    }
}

struct Box {
    Vec3 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    Vec3 hi{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
            -std::numeric_limits<float>::max()};
    bool empty() const { return lo.x > hi.x; }
    void add(Vec3 p) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    void add(const StaticMesh& mesh) {
        for (const StaticMesh::Part& part : mesh.parts) {
            for (const Vec3& p : part.positions) add(to_gltf(p));
        }
    }
};

std::string json_vec(Vec3 v) {
    return std::format("[{:.3f}, {:.3f}, {:.3f}]", v.x, v.y, v.z);
}

std::string json_string_list(const std::vector<std::string>& items) {
    std::string out = "[";
    for (size_t i = 0; i < items.size(); ++i) out += std::format("{}\"{}\"", i ? ", " : "", items[i]);
    return out + "]";
}

// One cell of a chassis table: what a component shows in one slot, one
// piece or several ("xwing_weapon2_pos_s01_1:weapon2_pos1,xwing_weapon2_neg_s01_1:weapon2_neg1").
struct Option {
    std::string slot;  // its table column: engine, booster, weapon_0, ...
    std::vector<std::pair<std::string, std::string>> pieces;  // piece, hardpoint it hangs on ("": the body's origin)
    std::vector<std::string> components;  // the Galaxies components that show it
};

// A mesh hung on the ship: a piece, an attachment (HOBJ) or a wing.
struct Placed {
    std::string node;
    std::string name;
    std::vector<Hardpoint> hardpoints;  // its own, in body space
};

// Its client data file's attachments: HOBJ (an appearance on a hardpoint,
// always shown: the X-wing's astromech dome) and WING (a template's
// appearance on a hardpoint, "" the body's origin, swung open by an angle
// about the ship's long axis: the X-wing's S-foils, the B-wing's wing).
struct Attachment {
    std::string appearance;
    std::string hardpoint;
    float open_degrees = 0;
    bool wing = false;
};

std::vector<Attachment> client_data_attachments(TreLibrary& library, ObjectTemplates& templates,
                                                const std::string& path) {
    std::vector<Attachment> out;
    if (path.empty() || !library.contains(path)) return out;
    const std::vector<uint8_t> bytes = library.read(path);
    const IffNode root = parse_iff_root(bytes);
    for (const IffNode& version : root.children) {
        if (!version.form) continue;
        for (const IffNode& c : version.children) {
            // IHOB: the same, then three floats (all zero in every ship's file read).
            if (!c.form && (c.tag == "HOBJ" || c.tag == "IHOB")) {
                const std::vector<std::string> words = iff_strings(c.data);
                if (words.size() >= 2) out.push_back({words[0], words[1], 0, false});
            } else if (c.form && c.tag == "WING") {
                const IffNode* data = c.child("DATA");
                if (!data) continue;
                IffReader r(data->data);
                const std::string tpl = r.cstring();
                Attachment a;
                a.hardpoint = r.cstring();
                a.open_degrees = r.f32();
                a.wing = true;
                if (library.contains(tpl)) a.appearance = templates.shared(tpl).appearance;
                if (!a.appearance.empty()) out.push_back(std::move(a));
            }
        }
    }
    return out;
}

Mat4 roll_about_z(float degrees) {
    const float a = degrees * 3.14159265f / 180.0f;
    Mat4 m;
    m.at(0, 0) = std::cos(a), m.at(0, 1) = -std::sin(a);
    m.at(1, 0) = std::sin(a), m.at(1, 1) = std::cos(a);
    return m;
}

} // namespace

void export_ship(TreLibrary& library, const ShipExportEntry& entry, const std::filesystem::path& out_root,
                 std::ostream& log) {
    const std::string template_path = "object/ship/player/shared_" + entry.player + ".iff";
    if (!library.contains(template_path)) throw std::runtime_error("no " + template_path);
    ObjectTemplates templates(library);
    const SharedObjectTemplate& tpl = templates.shared(template_path);
    if (tpl.appearance.empty()) throw std::runtime_error(template_path + ": no appearance");

    // Its chassis table: the player one's, else the plain one's.
    std::string table_path = "datatables/space/ship_chassis_" + entry.player + ".iff";
    if (!library.contains(table_path)) {
        std::string plain = entry.player.starts_with("player_") ? entry.player.substr(7) : entry.player;
        table_path = "datatables/space/ship_chassis_" + plain + ".iff";
    }
    std::vector<Option> options;
    if (library.contains(table_path)) {
        const DataTable table = parse_datatable(library.read(table_path));
        const int component_col = table.column("component");
        std::map<std::string, size_t> by_key;  // slot + cell -> index
        for (size_t row = 0; row < table.rows.size(); ++row) {
            const std::string component = component_col >= 0 ? table.text(row, component_col) : std::string();
            for (int col = 0; col < int(table.columns.size()); ++col) {
                if (col == component_col) continue;
                const std::string cell = table.text(row, col);
                if (cell.empty()) continue;
                const std::string key = table.columns[size_t(col)] + "|" + cell;
                auto [it, fresh] = by_key.try_emplace(key, options.size());
                if (fresh) {
                    Option o{table.columns[size_t(col)], {}, {}};
                    size_t start = 0;
                    while (start <= cell.size()) {
                        const size_t comma = std::min(cell.find(',', start), cell.size());
                        const std::string one = cell.substr(start, comma - start);
                        const size_t colon = one.find(':');
                        if (!one.empty()) {
                            o.pieces.emplace_back(one.substr(0, colon),
                                                  colon == std::string::npos ? "" : one.substr(colon + 1));
                        }
                        start = comma + 1;
                    }
                    options.push_back(std::move(o));
                }
                if (!component.empty()) options[it->second].components.push_back(component);
            }
        }
    }

    const std::filesystem::path dir = out_root / entry.id;
    std::filesystem::create_directories(dir);
    Gltf gltf;
    std::ostringstream asset_log;
    GltfAssets assets(library, gltf, dir, asset_log);

    // Galaxies built its starfighters about 1.28 times life size (its Z-95
    // 15.7 m long, its X-wing 16 m: 11.8 and 12.5 m in the films, as
    // Battlefront II's are): every ship is brought down to Battlefront's
    // scale, its hardpoints with it. (Its cockpit isn't: that's drawn round
    // the pilot's eye.)
    Mat4 scale;
    for (int i = 0; i < 3; ++i) scale.at(i, i) = ship_export_scale;
    StaticMesh body = load_static_appearance(library, tpl.appearance);
    transform_mesh(body, scale);
    std::vector<Hardpoint> body_hps = appearance_hardpoints(library, tpl.appearance);
    for (Hardpoint& hp : body_hps) hp.transform = scale * hp.transform;
    Box box;
    box.add(body);
    Gltf::Node root{.name = entry.id, .mesh = assets.add_static_mesh(body, entry.id)};
    std::vector<Gltf::Node> nodes;
    for (const Hardpoint& hp : body_hps) {
        const Mat4 m = to_gltf(hp.transform);
        nodes.push_back({.name = "hp_" + hp.name, .translation = Vec3{m.at(0, 3), m.at(1, 3), m.at(2, 3)}});
    }
    // Every hardpoint a mesh can hang on, in body space: the body's, then
    // those of what's hung on it (a wing's guns hang on the wing).
    std::map<std::string, Mat4> hang;
    for (const Hardpoint& hp : body_hps) hang.emplace(hp.name, hp.transform);
    std::map<std::string, Placed> placed;  // by node name
    std::set<std::string> missing;
    const auto place = [&](const std::string& node, const std::string& name, const std::string& path,
                           const Mat4& at, bool in_box) {
        StaticMesh mesh = load_static_appearance(library, path);
        transform_mesh(mesh, at);  // (`at` is in scaled body space: scaled already)
        if (in_box) box.add(mesh);
        nodes.push_back({.name = node, .mesh = assets.add_static_mesh(mesh, entry.id + "_" + name)});
        Placed p{node, name, {}};
        for (const Hardpoint& own : appearance_hardpoints(library, path)) {
            Hardpoint moved{own.name, at * own.transform};
            const Mat4 m = to_gltf(moved.transform);
            nodes.push_back({.name = "hp_" + name + "_" + own.name,
                             .translation = Vec3{m.at(0, 3), m.at(1, 3), m.at(2, 3)}});
            hang.emplace(own.name, moved.transform);
            p.hardpoints.push_back(std::move(moved));
        }
        placed[node] = std::move(p);
    };
    std::vector<std::string> attachment_nodes;
    if (!tpl.client_data.empty() && !library.contains(tpl.client_data)) missing.insert(tpl.client_data);
    for (const Attachment& a : client_data_attachments(library, templates, tpl.client_data)) {
        Mat4 at = scale;  // ("": the body's origin)
        if (!a.hardpoint.empty()) {
            const auto it = hang.find(a.hardpoint);
            if (it == hang.end()) {
                missing.insert(a.appearance + " (no hardpoint " + a.hardpoint + ")");
                continue;
            }
            at = it->second;
        }
        if (a.wing) at = at * roll_about_z(a.open_degrees);
        if (!library.contains(a.appearance)) {
            missing.insert(a.appearance);
            continue;
        }
        std::string stem = std::filesystem::path(a.appearance).stem().string();
        const std::string node = (a.wing ? "wing_" : "attach_") + stem;
        if (placed.contains(node)) continue;
        place(node, stem, a.appearance, at, true);
        attachment_nodes.push_back(node);
    }
    // The pieces, in passes: one hung on another's hardpoint waits for it.
    std::vector<std::vector<std::string>> option_nodes(options.size());
    std::set<std::pair<size_t, size_t>> done;
    for (int pass = 0; pass < 4; ++pass) {
        bool progress = false;
        for (size_t o = 0; o < options.size(); ++o) {
            for (size_t k = 0; k < options[o].pieces.size(); ++k) {
                if (done.contains({o, k})) continue;
                const auto& [name, hardpoint] = options[o].pieces[k];
                Mat4 at = scale;
                if (!hardpoint.empty()) {
                    const auto it = hang.find(hardpoint);
                    if (it == hang.end()) continue;
                    at = it->second;
                }
                const auto path = piece_path(library, templates, name);
                done.insert({o, k});
                progress = true;
                if (!path) {
                    missing.insert(name);
                    continue;
                }
                const std::string node = "piece_" + options[o].slot + "_" + name;
                if (!placed.contains(node)) place(node, name, *path, at, true);
                option_nodes[o].push_back(node);
            }
        }
        if (!progress) break;
    }
    for (size_t o = 0; o < options.size(); ++o) {
        for (size_t k = 0; k < options[o].pieces.size(); ++k) {
            if (!done.contains({o, k})) {
                missing.insert(options[o].pieces[k].first + " (no hardpoint " + options[o].pieces[k].second + ")");
            }
        }
    }
    for (Gltf::Node& n : nodes) {
        root.children.push_back(int(gltf.nodes.size()));
        gltf.nodes.push_back(std::move(n));
    }
    const int root_idx = int(gltf.nodes.size());
    gltf.nodes.push_back(std::move(root));
    gltf.scene_nodes = {root_idx};
    gltf.write(dir / (entry.id + ".gltf"));

    // The cockpit: its frame (CPIT's FRAM), drawn round a first-person pilot.
    std::string cockpit_frame;
    std::optional<Vec3> eye;
    const std::string cockpit = template_file_param(library, template_path, "cockpitFilename");
    if (!cockpit.empty() && library.contains(cockpit)) {
        const std::vector<uint8_t> bytes = library.read(cockpit);
        const IffNode root_cp = parse_iff_root(bytes);
        for (const IffNode& version : root_cp.children) {
            if (const IffNode* fram = version.form ? version.child("FRAM") : nullptr) {
                cockpit_frame = IffReader(fram->data).cstring();
            }
        }
    }
    bool cockpit_written = false;
    if (!cockpit_frame.empty() && library.contains(cockpit_frame)) {
        Gltf cp;
        GltfAssets cp_assets(library, cp, dir, asset_log);
        // In the ship's own (Galaxies-sized) space, round the pilot's eye:
        // scaled with the ship, it stays where the ship's canopy is.
        StaticMesh frame = load_static_appearance(library, cockpit_frame);
        transform_mesh(frame, scale);
        Box cb;
        cb.add(frame);
        if (!cb.empty()) {
            // The eye: the frame's middle across and along, a little over
            // half its height up (ASSUMPTION: where a seated pilot looks out).
            eye = Vec3{0, cb.lo.y + (cb.hi.y - cb.lo.y) * 0.55f, (cb.lo.z + cb.hi.z) / 2};
        }
        cp.nodes.push_back({.name = entry.id + "_cockpit", .mesh = cp_assets.add_static_mesh(frame, entry.id + "_cockpit")});
        cp.scene_nodes = {0};
        cp.write(dir / (entry.id + "_cockpit.gltf"));
        cockpit_written = true;
    }

    // The sidecar.
    std::ofstream json(dir / (entry.id + ".json"));
    json << "{\n";
    json << std::format("  \"id\": \"{}\",\n  \"template\": \"{}\",\n  \"appearance\": \"{}\",\n", entry.id,
                        template_path, tpl.appearance);
    json << std::format("  \"chassis_table\": \"{}\",\n", library.contains(table_path) ? table_path : "");
    json << std::format("  \"cockpit\": \"{}\",\n", cockpit_written ? entry.id + "_cockpit.gltf" : "");
    json << std::format("  \"eye\": {},\n", eye ? json_vec(*eye) : "null");
    json << std::format("  \"scale\": {},\n", ship_export_scale);
    json << std::format("  \"bounds\": [{}, {}],\n", json_vec(box.empty() ? Vec3{} : box.lo),
                        json_vec(box.empty() ? Vec3{} : box.hi));
    json << "  \"hardpoints\": {";
    for (size_t i = 0; i < body_hps.size(); ++i) {
        const Mat4 m = to_gltf(body_hps[i].transform);
        json << std::format("{}\n    \"{}\": {}", i ? "," : "", body_hps[i].name,
                            json_vec({m.at(0, 3), m.at(1, 3), m.at(2, 3)}));
    }
    json << "\n  },\n  \"attachments\": " << json_string_list(attachment_nodes) << ",\n";
    json << "  \"nodes\": {";
    bool first = true;
    for (const auto& [node, p] : placed) {
        json << std::format("{}\n    \"{}\": {{\"name\": \"{}\", \"hardpoints\": {{", first ? "" : ",", node, p.name);
        for (size_t i = 0; i < p.hardpoints.size(); ++i) {
            const Mat4 m = to_gltf(p.hardpoints[i].transform);
            json << std::format("{}\"{}\": {}", i ? ", " : "", p.hardpoints[i].name,
                                json_vec({m.at(0, 3), m.at(1, 3), m.at(2, 3)}));
        }
        json << "}}";
        first = false;
    }
    json << "\n  },\n  \"options\": [";
    first = true;
    size_t exported = 0;
    for (size_t o = 0; o < options.size(); ++o) {
        if (option_nodes[o].empty()) continue;
        ++exported;
        json << std::format("{}\n    {{\"slot\": \"{}\", \"nodes\": {}, \"components\": {}}}", first ? "" : ",",
                            options[o].slot, json_string_list(option_nodes[o]), json_string_list(options[o].components));
        first = false;
    }
    json << "\n  ]\n}\n";

    log << std::format("{}: {} ({} hardpoints), {} attachments, {} of {} options, cockpit {}, box {} {}", entry.id,
                       tpl.appearance, body_hps.size(), attachment_nodes.size(), exported, options.size(), cockpit_written ? cockpit_frame : "none",
                       json_vec(box.lo), json_vec(box.hi));
    log << "\n  client data " << (tpl.client_data.empty() ? "none" : tpl.client_data);
    for (const std::string& m : missing) log << "\n  missing " << m;
    log << "\n";
}

} // namespace swbfo::swg
