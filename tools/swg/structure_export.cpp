#include "swg/structure_export.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <ostream>
#include <sstream>
#include <stdexcept>

#include "swg/city_export.h"
#include "swg/manifest.h"
#include "swg/object_template.h"
#include "swg/portal_layout.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/world.h"

namespace swbfo::swg {

namespace {

// A boundary into game space (x mirrored), if it's a shape we keep.
bool area_of(const TerrainBoundary& b, StructureArea& out) {
    out.feather = b.feather;
    out.feather_amount = b.feather_amount;
    if (b.kind == TerrainBoundary::Kind::rectangle) {
        out.circle = false;
        out.min_x = -b.max_x;
        out.max_x = -b.min_x;
        out.min_z = b.min_z;
        out.max_z = b.max_z;
        return true;
    }
    if (b.kind == TerrainBoundary::Kind::circle) {
        out.circle = true;
        out.center_x = -b.center_x;
        out.center_z = b.center_z;
        out.radius = b.radius;
        return true;
    }
    return false;  // polygons and polylines: none in structure layers seen so far
}

void walk(const TerrainLayer& layer, StructureTerrain& out) {
    if (!layer.enabled) return;
    for (const TerrainLayer::Step& step : layer.steps) {
        if (step.is_layer) {
            walk(layer.children[step.layer], out);
            continue;
        }
        const TerrainAffector& a = step.affector;
        const bool flatten = a.kind == TerrainAffector::Kind::height_constant && a.operation == 0;
        const bool clear = a.kind == TerrainAffector::Kind::flora && a.flora_entry < 0;
        if (!flatten && !clear) continue;
        for (const TerrainBoundary& b : layer.boundaries) {
            StructureArea area;
            if (!area_of(b, area)) continue;
            area.height = flatten ? a.value : 0;
            auto& list = flatten ? out.flatten : out.clear;
            // A layer clears each flora kind with an affector of its own: once a boundary.
            const bool seen = std::any_of(list.begin(), list.end(), [&](const StructureArea& o) {
                return o.circle == area.circle && o.min_x == area.min_x && o.max_x == area.max_x &&
                       o.min_z == area.min_z && o.max_z == area.max_z && o.center_x == area.center_x &&
                       o.center_z == area.center_z && o.radius == area.radius;
            });
            if (!seen) list.push_back(area);
        }
    }
}

// A [flatten] or [clear] section for an area.
std::string area_section(const char* name, const StructureArea& a) {
    std::string out = std::format("\n[{}]\n", name);
    if (a.circle) {
        out += std::format("Circle = {} {} {}\n", a.center_x, a.center_z, a.radius);
    } else {
        out += std::format("Rectangle = {} {} {} {}\n", a.min_x, a.min_z, a.max_x, a.max_z);
    }
    return out + std::format("Feather = {}\nAmount = {}\nHeight = {}\n", int(a.feather), a.feather_amount, a.height);
}

} // namespace

bool export_alone(TreLibrary& library, const std::string& template_name, const std::filesystem::path& out_dir,
                  const std::string& name, std::ostream& log, const std::string& layout) {
    CityExport city;
    city.use_nodes = true;
    if (!layout.empty()) city.portal_layouts[normalize_path(template_name)] = normalize_path(layout);
    SnapshotNode node;
    node.id = 1;
    node.parent_id = 0;
    node.template_name = template_name;
    city.nodes = {node};
    city.radius = 1;
    city.bake = out_dir / name;
    city.models_dir = out_dir / "models";
    std::ostringstream quiet;
    export_city(library, city, quiet);
    const std::string text = quiet.str();
    // Its model lines (solids, floors, doors), for the log.
    std::istringstream lines(text);
    std::string line;
    bool placed = false;
    while (std::getline(lines, line)) {
        if (line.starts_with("  building ") || line.starts_with("  model ") || line.starts_with("  not placed") ||
            line.starts_with("  appearance/")) {  // (a model's error)
            log << "  " << line << "\n";
        }
        if (line.starts_with("placed ") && !line.starts_with("placed 0 objects")) placed = true;
    }
    return placed;
}

StructureTerrain structure_terrain(const std::vector<TerrainLayer>& layers) {
    StructureTerrain out;
    for (const TerrainLayer& layer : layers) walk(layer, out);
    return out;
}

size_t export_structures(TreLibrary& library, const std::filesystem::path& structures_ini,
                         const std::filesystem::path& out_dir, std::ostream& log) {
    const core::Ini ini = core::Ini::load(structures_ini);
    std::filesystem::create_directories(out_dir / "models");
    ObjectTemplates templates(library);
    size_t done = 0, failed = 0;
    for (const core::Ini::Section& section : ini.sections()) {
        if (section.name != "structure") continue;
        // A Battlefront II model (a command post, docs/CITY_BATTLES.md Part 7):
        // nothing of Galaxies' to export; the client draws its model.
        if (section.get("Model").has_value()) continue;
        // Ground alone (a city landing pad, docs/CITY_BATTLES.md Part 8): no
        // Template and no Model, only Bounds; nothing to export either.
        if (!section.get("Template").has_value() && section.get("Bounds").has_value()) continue;
        const std::string id = section.get("Id").value_or("");
        const std::string template_name = normalize_path(section.get("Template").value_or(""));
        if (id.empty() || template_name.empty()) {
            throw std::runtime_error(structures_ini.string() + ": a [structure] needs Id and Template");
        }
        log << std::format("{} ({})\n", id, template_name);
        // Layout: a portal layout drawn in place of the template's own. The
        // player corvette's names a file no archive holds; its whole interior
        // (76 cells and its hull) has no template of its own.
        const std::string layout_file = normalize_path(section.get("Layout").value_or(""));
        try {
            if (!layout_file.empty()) {
                if (!library.contains(layout_file)) throw std::runtime_error("no " + layout_file + " in any archive");
                templates.set_portal_layout(template_name, layout_file);
                log << std::format("  layout {}\n", layout_file);
            }
            const SharedObjectTemplate& shared = templates.shared(template_name);
            if (!export_alone(library, template_name, out_dir, id, log, layout_file)) {
                throw std::runtime_error("nothing placed");
            }
            std::string construction;
            if (const auto c = section.get("Construction"); c && !c->empty()) {
                if (export_alone(library, normalize_path(*c), out_dir, id + "_construction", log)) {
                    construction = id + "_construction";
                } else {
                    log << "  construction site: nothing placed\n";
                }
            }
            // Its collision's bounds (game space).
            double min_x = 1e30, min_z = 1e30, max_x = -1e30, max_z = -1e30, top = -1e30;
            const core::MapCollision collision = core::load_map_collision(core::map_collision_path(out_dir / id));
            for (const auto& t : collision.triangles) {
                for (const core::Vec3& v : {t.a, t.b, t.c}) {
                    min_x = std::min(min_x, v.x), max_x = std::max(max_x, v.x);
                    min_z = std::min(min_z, v.z), max_z = std::max(max_z, v.z);
                    top = std::max(top, v.y);
                }
            }
            std::ostringstream out;
            out << "; " << id << ": written by swgtool export-structures (docs/HOUSING.md)\n[structure]\n";
            out << "Id = " << id << "\nTemplate = " << template_name << "\n";
            if (!construction.empty()) out << "Construction = " << construction << "\n";
            out << "Building = " << (shared.portal_layout.empty() ? "no" : "yes") << "\n";
            out << std::format("ClearFloraRadius = {}\n", shared.clear_flora_radius);
            if (!collision.triangles.empty()) {
                out << std::format("Bounds = {} {} {} {}\nTop = {}\n", min_x, min_z, max_x, max_z, top);
            }
            // Galaxies' servers named a structure's terrain layer (the client
            // templates leave it empty), so the structures file may: TerrainLayer.
            const std::string layer = normalize_path(section.get("TerrainLayer").value_or(shared.terrain_layer));
            if (!layer.empty()) out << "TerrainLayer = " << layer << "\n";
            if (!shared.footprint.empty() && library.contains(shared.footprint)) {
                const StructureFootprint f = parse_footprint(library.read(shared.footprint));
                out << "\n[footprint]\nFile = " << shared.footprint << "\n"
                    << std::format("Columns = {}\nRows = {}\nPivot = {} {}\nCell = {} {}\n", f.columns, f.rows,
                                   f.pivot_column, f.pivot_row, f.cell_width, f.cell_height);
                for (const std::string& row : f.grid) out << "Row = " << row << "\n";
            } else {
                log << std::format("  no footprint ({})\n", shared.footprint.empty() ? "none named" : shared.footprint);
            }
            StructureTerrain terrain;
            if (!layer.empty() && library.contains(layer)) {
                terrain = structure_terrain(parse_terrain_layer_file(library.read(layer)));
            } else if (!layer.empty()) {
                log << std::format("  terrain layer {} not found\n", layer);
            }
            for (const StructureArea& a : terrain.flatten) out << area_section("flatten", a);
            for (const StructureArea& a : terrain.clear) out << area_section("clear", a);
            // Its doorways from outside: the portals out of its outdoor
            // cell (cell 0), game axes, the building at its origin.
            size_t doors = 0, rooms = 0;
            if (!shared.portal_layout.empty() && library.contains(shared.portal_layout)) {
                const PortalLayout layout = parse_portal_layout(library.read(shared.portal_layout));
                if (!layout.cells.empty()) {
                    for (const PortalLayout::CellPortal& p : layout.cells[0].portals) {
                        if (!p.passable || p.portal < 0 || size_t(p.portal) >= layout.portals.size()) continue;
                        const std::vector<Vec3>& polygon = layout.portals[size_t(p.portal)];
                        if (polygon.size() < 3) continue;
                        out << "\n[door]\nQuad =";
                        for (const Vec3& v : polygon) {
                            const Vec3 g = to_gltf(v);
                            out << std::format(" {} {} {}", g.x, g.y, g.z);
                        }
                        out << "\n";
                        ++doors;
                    }
                }
                // Its rooms' floors (H3, decor): each cell's walkable
                // triangles, game axes, where decor may stand.
                for (size_t c = 1; c < layout.cells.size(); ++c) {
                    const PortalLayout::Cell& cell = layout.cells[c];
                    if (cell.floor.empty() || !library.contains(cell.floor)) continue;
                    const FloorMesh floor = parse_floor(library.read(cell.floor));
                    if (floor.triangles.empty()) continue;
                    out << std::format("\n[room]\nCell = {}\nName = {}\n", c, cell.name);
                    for (const FloorMesh::Triangle& t : floor.triangles) {
                        if (t.corners[0] >= floor.vertices.size() || t.corners[1] >= floor.vertices.size() ||
                            t.corners[2] >= floor.vertices.size()) {
                            continue;
                        }
                        out << "Triangle =";
                        for (const uint32_t corner : t.corners) {
                            const Vec3 g = to_gltf(floor.vertices[corner]);
                            out << std::format(" {} {} {}", g.x, g.y, g.z);
                        }
                        out << "\n";
                    }
                    ++rooms;
                }
            }
            std::ofstream(out_dir / (id + ".structure.ini"), std::ios::binary) << out.str();
            log << std::format("  {} collision triangles, bounds x {:.1f}..{:.1f} z {:.1f}..{:.1f}; layer {} ({} flatten, {} clear); {} doors, {} rooms\n",
                               collision.triangles.size(), min_x, max_x, min_z, max_z,
                               layer.empty() ? "none" : layer, terrain.flatten.size(),
                               terrain.clear.size(), doors, rooms);
            ++done;
        } catch (const std::exception& error) {
            log << std::format("  FAILED: {}\n", error.what());
            ++failed;
        }
    }
    log << std::format("{} structures exported to {}, {} failed\n", done, out_dir.string(), failed);
    return done;
}

} // namespace swbfo::swg
