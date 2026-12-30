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
#include "swg/portal_layout.h"
#include "swg/static_mesh.h"
#include "swbfo/core/vehicle.h"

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
        // Freighters (the YT-1300, Decimator, YKL-37R and SoroSuub yacht name
        // only a building, a POB: their outside is drawn). Not the Y-8 mining
        // ship (user, 2026-12-24): its rig makes it about 126 m tall.
        {"swg_ship_yt1300", "player_yt1300"},
        {"swg_ship_decimator", "player_decimator"},
        {"swg_ship_firespray", "player_firespray"},
        {"swg_ship_ykl37r", "player_ykl37r"},
        {"swg_ship_sorosuub_space_yacht", "player_sorosuub_space_yacht"},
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
std::string attachment_template(TreLibrary& library, const std::string& name) {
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
    const auto it = attachments.find(name);
    return it == attachments.end() ? std::string() : it->second;
}

std::optional<std::string> piece_path(TreLibrary& library, ObjectTemplates& templates, const std::string& name) {
    if (const std::string tpl = attachment_template(library, name); !tpl.empty()) {
        const std::string& appearance = templates.shared(tpl).appearance;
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
    std::string rides;                  // the wing it swings with ("" none)
};

// Its client data file's attachments: HOBJ (an appearance on a hardpoint,
// always shown: the X-wing's astromech dome) and WING (a template's
// appearance, its DATA the template, the degrees it swings open about the
// ship's long axis, the seconds it takes and a sound; its PSOR where it
// rests shut, a position and three angles: the X-wing's S-foils, shut flat
// and open 14 degrees each way, and the B-wing's wing, shut turned 90
// degrees to lie flat, open hanging under the cockpit).
struct Attachment {
    std::string appearance;
    std::string hardpoint;
    float open_degrees = 0;
    float open_seconds = 0;
    Vec3 rest_position;
    Vec3 rest_degrees;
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
                a.open_degrees = r.f32();
                a.open_seconds = r.f32();
                if (const IffNode* psor = c.child("PSOR"); psor && psor->data.size() >= 24) {
                    IffReader pr(psor->data);
                    a.rest_position = {pr.f32(), pr.f32(), pr.f32()};
                    a.rest_degrees = {pr.f32(), pr.f32(), pr.f32()};
                }
                a.wing = true;
                if (library.contains(tpl)) a.appearance = templates.shared(tpl).appearance;
                if (!a.appearance.empty()) out.push_back(std::move(a));
            }
        }
    }
    return out;
}

// `m` with its rotation's columns made unit length (a uniformly scaled
// hardpoint's frame, rigid).
Mat4 unscaled(Mat4 m) {
    for (int c = 0; c < 3; ++c) {
        const float n = std::sqrt(m.at(0, c) * m.at(0, c) + m.at(1, c) * m.at(1, c) + m.at(2, c) * m.at(2, c));
        if (n > 1e-6f) {
            for (int r = 0; r < 3; ++r) m.at(r, c) /= n;
        }
    }
    return m;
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
    // Its body: its appearance, or a freighter's (no appearance, only a
    // building: a POB) its outside, the layout's cell 0 (no interior: docs/SHIPS.md Part 7).
    // Its cockpit then: the room named for it (its "cockpit" or "bridge").
    std::string appearance = tpl.appearance, room_cockpit;
    if (appearance.empty() && !tpl.portal_layout.empty() && library.contains(tpl.portal_layout)) {
        const PortalLayout layout = parse_portal_layout(library.read(tpl.portal_layout));
        if (!layout.cells.empty()) appearance = layout.cells[0].appearance;
        for (const PortalLayout::Cell& cell : layout.cells) {
            if (room_cockpit.empty() && (cell.appearance.find("_cockpit") != std::string::npos ||
                                         cell.appearance.find("_bridge") != std::string::npos)) {
                room_cockpit = cell.appearance;
            }
        }
    }
    if (appearance.empty()) throw std::runtime_error(template_path + ": no appearance");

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
    StaticMesh body = load_static_appearance(library, appearance);
    transform_mesh(body, scale);
    std::vector<Hardpoint> body_hps = appearance_hardpoints(library, appearance);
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
    std::map<std::string, std::string> hang_rides;  // a hardpoint's wing, if it's on one
    for (const Hardpoint& hp : body_hps) hang.emplace(hp.name, hp.transform);
    std::map<std::string, Placed> placed;  // by node name
    std::set<std::string> missing;
    // Its wings, shut: how each swings (in glTF space, about its axis through
    // its pivot, right-handed), and the box with them all shut (landed, the
    // B-wing's lies flat: open, it hangs 12 m under the cockpit).
    struct Wing {
        Vec3 pivot, axis;
        float close_degrees = 0, seconds = 0;
        Mat4 close;  // shutting it, in Galaxies' body space
    };
    std::map<std::string, Wing> wings;
    Box shut_box = box;
    // What's drawn with its wings shut, triangle by triangle (glTF space), for
    // its solids landed (core landed_solids_of: the owner, 2026-12-30, "yes,
    // landed ships should block players").
    std::vector<std::array<core::Vec3, 3>> shut_triangles;
    const auto add_shut = [&](const StaticMesh& mesh) {
        for (const StaticMesh::Part& part : mesh.parts) {
            for (size_t k = 0; k + 2 < part.indices.size(); k += 3) {
                std::array<core::Vec3, 3> t;
                bool whole = true;
                for (size_t c = 0; c < 3; ++c) {
                    if (part.indices[k + c] >= part.positions.size()) {
                        whole = false;
                        break;
                    }
                    const Vec3 g = to_gltf(part.positions[part.indices[k + c]]);
                    t[c] = core::Vec3{g.x, g.y, g.z};
                }
                if (whole) shut_triangles.push_back(t);
            }
        }
    };
    add_shut(body);
    const auto place = [&](const std::string& node, const std::string& name, const std::string& path,
                           const Mat4& at, const std::string& rides) {
        StaticMesh mesh = load_static_appearance(library, path);
        transform_mesh(mesh, at);  // (`at` is in scaled body space: scaled already)
        box.add(mesh);
        if (rides.empty()) {
            shut_box.add(mesh);
            add_shut(mesh);
        } else {
            StaticMesh shut = mesh;
            transform_mesh(shut, wings.at(rides).close);
            shut_box.add(shut);
            add_shut(shut);
        }
        nodes.push_back({.name = node, .mesh = assets.add_static_mesh(mesh, entry.id + "_" + name)});
        Placed p{node, name, {}, rides};
        for (const Hardpoint& own : appearance_hardpoints(library, path)) {
            Hardpoint moved{own.name, at * own.transform};
            const Mat4 m = to_gltf(moved.transform);
            nodes.push_back({.name = "hp_" + name + "_" + own.name,
                             .translation = Vec3{m.at(0, 3), m.at(1, 3), m.at(2, 3)}});
            hang.emplace(own.name, moved.transform);
            if (!rides.empty()) hang_rides.emplace(own.name, rides);
            p.hardpoints.push_back(std::move(moved));
        }
        placed[node] = std::move(p);
    };
    // A freighter's turret (a piece on a "turretyaw" hardpoint: the YT-1300's
    // two): the piece, its base, turns about that hardpoint; its client data
    // hangs a body on the base's "turretpitch" hardpoint, which tips, and
    // barrels on the body. Each a node at its hinge (its mesh about it), the
    // body under the base and the barrels and hardpoints under what they hang
    // on, so the client turns them for its gunner (galaxies_ships.gd).
    struct Turret {
        std::string slot, pitch;
        Vec3 at;  // where it turns, glTF space
    };
    std::map<std::string, Turret> turrets;  // by its piece's node
    const auto place_turret = [&](const std::string& node, const std::string& name, const std::string& path,
                                  const Mat4& at, const std::string& slot) {
        struct Part {
            int index = -1;  // in gltf.nodes, once written
            Vec3 pivot;      // in glTF space
            std::vector<int> children;
            std::string name;
            StaticMesh mesh;
        };
        std::vector<Part> parts;
        std::map<std::string, std::pair<Mat4, size_t>> local;  // hardpoint -> where, its part
        Placed p{node, name, {}, ""};
        std::set<std::string> taken;
        std::vector<std::pair<std::string, std::pair<Vec3, size_t>>> hp_nodes;
        const auto add_part = [&](const std::string& part_name, const std::string& file, const Mat4& where) {
            Part part{.pivot = to_gltf(Vec3{where.at(0, 3), where.at(1, 3), where.at(2, 3)}), .name = part_name};
            part.mesh = load_static_appearance(library, file);
            transform_mesh(part.mesh, where);
            box.add(part.mesh);
            shut_box.add(part.mesh);
            add_shut(part.mesh);
            Mat4 back;  // its mesh about its hinge
            back.at(0, 3) = -where.at(0, 3), back.at(1, 3) = -where.at(1, 3), back.at(2, 3) = -where.at(2, 3);
            transform_mesh(part.mesh, back);
            parts.push_back(std::move(part));
            for (const Hardpoint& own : appearance_hardpoints(library, file)) {
                Hardpoint moved{own.name, where * own.transform};
                local[own.name] = {moved.transform, parts.size() - 1};
                std::string unique = own.name;
                for (int n = 2; taken.contains(unique); ++n) unique = own.name + "_" + std::to_string(n);
                taken.insert(unique);
                const Mat4 m = to_gltf(moved.transform);
                hp_nodes.push_back({"hp_" + name + "_" + unique, {Vec3{m.at(0, 3), m.at(1, 3), m.at(2, 3)}, parts.size() - 1}});
                moved.name = unique;
                p.hardpoints.push_back(std::move(moved));
            }
        };
        add_part(node, path, at);
        std::string pitch;
        if (const std::string t = attachment_template(library, name); !t.empty()) {
            const std::string cdf = templates.shared(t).client_data;
            for (const Attachment& a : client_data_attachments(library, templates, cdf)) {
                if (a.wing) continue;
                const auto it = local.find(a.hardpoint);
                if (it == local.end() || !library.contains(a.appearance)) {
                    missing.insert(a.appearance + " (on " + name + "'s " + a.hardpoint + ")");
                    continue;
                }
                const size_t parent = it->second.second;
                const std::string stem = std::filesystem::path(a.appearance).stem().string();
                const bool tips = pitch.empty() && a.hardpoint.starts_with("turretpitch");
                // ("part_": not "piece_", which the client shows and hides by its parts)
                const std::string part_name = "part_" + node.substr(std::string_view("piece_").size()) + "_" + stem +
                                              (tips ? "" : "_" + a.hardpoint);
                add_part(part_name, a.appearance, it->second.first);
                parts.back().index = -2 - int(parent);  // (its parent, until written)
                if (tips) pitch = part_name;
            }
        }
        // Written children first: hardpoints, then parts deepest first.
        for (const auto& [hp, where] : hp_nodes) {
            const Vec3 rel = where.first - parts[where.second].pivot;
            parts[where.second].children.push_back(int(gltf.nodes.size()));
            gltf.nodes.push_back({.name = hp, .translation = rel});
        }
        for (size_t k = parts.size(); k-- > 1;) {
            const size_t parent = size_t(-2 - parts[k].index);
            Gltf::Node n{.name = parts[k].name, .translation = parts[k].pivot - parts[parent].pivot,
                         .mesh = assets.add_static_mesh(parts[k].mesh, entry.id + "_" + parts[k].name),
                         .children = parts[k].children};
            parts[parent].children.push_back(int(gltf.nodes.size()));
            gltf.nodes.push_back(std::move(n));
        }
        nodes.push_back({.name = node, .translation = parts[0].pivot,
                         .mesh = assets.add_static_mesh(parts[0].mesh, entry.id + "_" + name),
                         .children = parts[0].children});
        placed[node] = std::move(p);
        turrets[node] = {slot, pitch, parts[0].pivot};  // (no body: it only turns, the Y-wing's ion turret)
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
        if (a.wing) {
            // Where it rests shut (only turns about the long axis seen:
            // ASSUMPTION, any other angle is left out and logged).
            Mat4 rest = roll_about_z(a.rest_degrees.z);
            rest.at(0, 3) = a.rest_position.x, rest.at(1, 3) = a.rest_position.y, rest.at(2, 3) = a.rest_position.z;
            at = at * rest;
            if (a.rest_degrees.x != 0 || a.rest_degrees.y != 0) missing.insert(a.appearance + " (turned off its long axis)");
        }
        const Mat4 hinge = at;
        if (a.wing) at = at * roll_about_z(a.open_degrees);
        if (!library.contains(a.appearance)) {
            missing.insert(a.appearance);
            continue;
        }
        std::string stem = std::filesystem::path(a.appearance).stem().string();
        const std::string node = (a.wing ? "wing_" : "attach_") + stem;
        if (placed.contains(node)) continue;
        std::string rides;
        if (a.wing) {
            // Open, it's turned open_degrees about its hardpoint's z; shut,
            // back. Mirrored into glTF's right-handed space, a turn about
            // the mirrored axis goes the other way: shutting, +open there.
            const Mat4 frame = unscaled(hinge);
            const Mat4 g = to_gltf(frame);
            Wing w{.pivot = {g.at(0, 3), g.at(1, 3), g.at(2, 3)},
                   .axis = {g.at(0, 2), g.at(1, 2), g.at(2, 2)},
                   .close_degrees = a.open_degrees,
                   .seconds = a.open_seconds,
                   .close = frame * roll_about_z(-a.open_degrees) * frame.inverse_rigid()};
            wings[node] = w;
            rides = node;
        } else if (!a.hardpoint.empty() && hang_rides.contains(a.hardpoint)) {
            rides = hang_rides.at(a.hardpoint);
        }
        place(node, stem, a.appearance, at, rides);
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
                std::string rides;
                if (!hardpoint.empty()) {
                    const auto it = hang.find(hardpoint);
                    if (it == hang.end()) continue;
                    at = it->second;
                    if (const auto r = hang_rides.find(hardpoint); r != hang_rides.end()) rides = r->second;
                }
                const auto path = piece_path(library, templates, name);
                done.insert({o, k});
                progress = true;
                if (!path) {
                    missing.insert(name);
                    continue;
                }
                const std::string node = "piece_" + options[o].slot + "_" + name;
                if (!placed.contains(node)) {
                    if (rides.empty() && hardpoint.starts_with("turretyaw")) {
                        place_turret(node, name, *path, at, options[o].slot);
                    } else {
                        place(node, name, *path, at, rides);
                    }
                }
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
    if ((cockpit_frame.empty() || !library.contains(cockpit_frame)) && !room_cockpit.empty() &&
        library.contains(room_cockpit)) {
        cockpit_frame = room_cockpit;  // (a freighter's: drawn round its pilot as a cockpit is)
    }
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
            // (A freighter's cockpit room needn't be on its middle: the YT-1300's
            // is out to one side.)
            const float across = cockpit_frame == room_cockpit ? (cb.lo.x + cb.hi.x) / 2 : 0.0f;
            eye = Vec3{across, cb.lo.y + (cb.hi.y - cb.lo.y) * 0.55f, (cb.lo.z + cb.hi.z) / 2};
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
                        template_path, appearance);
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
    // Each wing and what swings with it (its pieces and their hardpoints' nodes).
    json << std::format("  \"shut_bounds\": [{}, {}],\n", json_vec(shut_box.empty() ? Vec3{} : shut_box.lo),
                        json_vec(shut_box.empty() ? Vec3{} : shut_box.hi));
    // Its solids landed, wings shut (lo x y z, hi x y z each): galaxies_ship_classes.py's LandedSolid.
    json << "  \"landed_solids\": [";
    {
        const auto solids = core::landed_solids_of(shut_triangles);
        for (size_t i = 0; i < solids.size(); ++i) {
            const auto& [lo, hi] = solids[i];
            json << std::format("{}[{:.3f}, {:.3f}, {:.3f}, {:.3f}, {:.3f}, {:.3f}]", i ? ", " : "", lo.x, lo.y, lo.z,
                                hi.x, hi.y, hi.z);
        }
    }
    json << "],\n";
    json << "  \"wings\": {";
    bool first_wing = true;
    for (const auto& [node, w] : wings) {
        std::vector<std::string> riders;
        for (const auto& [other, p] : placed) {
            if (p.rides != node) continue;
            if (other != node) riders.push_back(other);
            for (const Hardpoint& hp : p.hardpoints) riders.push_back("hp_" + p.name + "_" + hp.name);
        }
        json << std::format("{}\n    \"{}\": {{\"pivot\": {}, \"axis\": {}, \"close_degrees\": {}, \"seconds\": {}, "
                            "\"riders\": {}}}",
                            first_wing ? "" : ",", node, json_vec(w.pivot), json_vec(w.axis), w.close_degrees, w.seconds,
                            json_string_list(riders));
        first_wing = false;
    }
    json << (wings.empty() ? "},\n" : "\n  },\n");
    // Each turret (by its piece's node): its slot and the node that tips.
    json << "  \"turrets\": {";
    bool first_turret = true;
    for (const auto& [node, t] : turrets) {
        json << std::format("{}\n    \"{}\": {{\"slot\": \"{}\", \"pitch\": \"{}\", \"at\": {}}}", first_turret ? "" : ",", node,
                            t.slot, t.pitch, json_vec(t.at));
        first_turret = false;
    }
    json << (turrets.empty() ? "},\n" : "\n  },\n");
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
                       appearance, body_hps.size(), attachment_nodes.size(), exported, options.size(), cockpit_written ? cockpit_frame : "none",
                       json_vec(box.lo), json_vec(box.hi));
    log << "\n  client data " << (tpl.client_data.empty() ? "none" : tpl.client_data);
    for (const std::string& m : missing) log << "\n  missing " << m;
    log << "\n";
}

} // namespace swbfo::swg
