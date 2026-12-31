#include "swg/building_export.h"

#include <format>
#include <fstream>
#include <ostream>
#include <stdexcept>

#include "swg/appearance_collision.h"
#include "swg/building_patch.h"
#include "swg/gltf_assets.h"
#include "swg/portal_layout.h"
#include "swbfo/core/world.h"

namespace swbfo::swg {
namespace {

std::string json_string(const std::string& s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
        }
        out += c;
    }
    return out + "\"";
}

std::string json_vec3(Vec3 v) {
    return std::format("[{:.4f},{:.4f},{:.4f}]", v.x, v.y, v.z);
}

const char* light_kind(PortalLayout::Light::Kind kind) {
    switch (kind) {
    case PortalLayout::Light::Kind::ambient: return "ambient";
    case PortalLayout::Light::Kind::parallel: return "parallel";
    case PortalLayout::Light::Kind::point: return "point";
    }
    return "unknown";
}

int add_floor_mesh(Gltf& gltf, const FloorMesh& floor, const std::string& name) {
    std::vector<Vec3> positions;
    for (const Vec3& v : floor.vertices) {
        positions.push_back(to_gltf(v));
    }
    std::vector<uint32_t> indices;
    for (const FloorMesh::Triangle& t : floor.triangles) {
        append_triangle(indices, t.corners[0], t.corners[1], t.corners[2]);
    }
    Gltf::Primitive primitive;
    primitive.attributes["POSITION"] = gltf.add_vec3(positions, true);
    primitive.indices = gltf.add_indices(indices);
    gltf.meshes.push_back({.name = name, .primitives = {primitive}});
    return int(gltf.meshes.size() - 1);
}

constexpr float wall_height = 3.0f;

// Collision walls: vertical quads rising from each uncrossable floor edge
// (to under the floor over it, if one is, piece by piece: wall_pieces_below).
// Each quad is emitted with both windings so it blocks from either side.
int add_wall_mesh(Gltf& gltf, const FloorMesh& floor, const std::string& name) {
    std::vector<Vec3> positions;
    std::vector<uint32_t> indices;
    for (const auto& [a, b] : floor_walls(floor)) {
        for (const WallPiece& piece : wall_pieces_below(floor, a, b, wall_height)) {
            const uint32_t base = uint32_t(positions.size());
            const Vec3 up{0, piece.height, 0};
            positions.insert(positions.end(), {to_gltf(piece.a), to_gltf(piece.b), to_gltf(piece.b + up),
                                               to_gltf(piece.a + up)});
            indices.insert(indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
            indices.insert(indices.end(), {base, base + 2, base + 1, base, base + 3, base + 2});
        }
    }
    if (positions.empty()) {
        return -1;
    }
    Gltf::Primitive primitive;
    primitive.attributes["POSITION"] = gltf.add_vec3(positions, true);
    primitive.indices = gltf.add_indices(indices);
    gltf.meshes.push_back({.name = name, .primitives = {primitive}});
    return int(gltf.meshes.size() - 1);
}

core::Vec3 to_core(Vec3 v) {
    const Vec3 g = to_gltf(v);
    return {g.x, g.y, g.z};
}

// The floors and walls for core/ movement, in the same building space.
void add_collision(core::BuildingCollision& collision, const FloorMesh& floor, int cell) {
    for (const FloorMesh::Triangle& t : floor.triangles) {
        collision.floors.push_back({to_core(floor.vertices[size_t(t.corners[0])]),
                                    to_core(floor.vertices[size_t(t.corners[1])]),
                                    to_core(floor.vertices[size_t(t.corners[2])]), cell});
    }
    for (const auto& [a, b] : floor_walls(floor)) {
        for (const WallPiece& piece : wall_pieces_below(floor, a, b, wall_height)) {
            collision.walls.push_back({to_core(piece.a), to_core(piece.b), piece.height});
        }
    }
}

// The layout's portals and cells, and a patch's cells after them (each
// opening a portal of its own, linked from the outside too).
std::string sidecar_json(PortalLayout layout, const std::string& pob_path, const BuildingPatch* patch) {
    if (patch != nullptr) {
        for (const BuildingPatch::Cell& added : patch->cells) {
            PortalLayout::Cell cell{.name = added.name, .can_see_parent = true, .lights = added.lights};
            for (const std::vector<Vec3>& opening : added.openings) {
                const int32_t portal = int32_t(layout.portals.size());
                layout.portals.push_back(opening);
                cell.portals.push_back({.portal = portal, .target_cell = 0});
                layout.cells[0].portals.push_back({.portal = portal, .target_cell = int32_t(layout.cells.size())});
            }
            layout.cells.push_back(std::move(cell));
        }
    }
    std::string json = std::format("{{\n  \"source\": {},\n  \"portals\": [", json_string(pob_path));
    for (size_t p = 0; p < layout.portals.size(); ++p) {
        json += p ? ",\n    [" : "\n    [";
        for (size_t v = 0; v < layout.portals[p].size(); ++v) {
            json += (v ? "," : "") + json_vec3(to_gltf(layout.portals[p][v]));
        }
        json += "]";
    }
    json += "\n  ],\n  \"cells\": [";
    for (size_t c = 0; c < layout.cells.size(); ++c) {
        const PortalLayout::Cell& cell = layout.cells[c];
        json += std::format("{}\n    {{\"name\": {}, \"appearance\": {}, \"floor\": {}, \"can_see_parent\": {},\n"
                            "     \"portals\": [",
                            c ? "," : "", json_string(cell.name), json_string(cell.appearance), json_string(cell.floor),
                            cell.can_see_parent);
        for (size_t p = 0; p < cell.portals.size(); ++p) {
            const PortalLayout::CellPortal& portal = cell.portals[p];
            json += std::format("{}{{\"portal\": {}, \"target_cell\": {}, \"passable\": {}, \"door\": {}}}",
                                p ? ", " : "", portal.portal, portal.target_cell, portal.passable,
                                json_string(portal.door_style));
        }
        json += "],\n     \"lights\": [";
        for (size_t l = 0; l < cell.lights.size(); ++l) {
            const PortalLayout::Light& light = cell.lights[l];
            const Mat4 m = to_gltf(light.transform);
            const Vec3 position{m.at(0, 3), m.at(1, 3), m.at(2, 3)};
            // The direction light travels: the transform's -Z (see PortalLayout::Light).
            const Vec3 direction = normalized(Vec3{-m.at(0, 2), -m.at(1, 2), -m.at(2, 2)});
            json += std::format(
                "{}\n       {{\"kind\": \"{}\", \"color\": [{:.3f},{:.3f},{:.3f}], \"position\": {}, \"direction\": {}, "
                "\"attenuation\": [{:.4f},{:.4f},{:.4f}]}}",
                l ? "," : "", light_kind(light.kind), light.diffuse[1], light.diffuse[2], light.diffuse[3],
                json_vec3(position), json_vec3(direction), light.attenuation[0], light.attenuation[1],
                light.attenuation[2]);
        }
        json += "]}";
    }
    return json + "\n  ]\n}\n";
}

} // namespace

std::string patched_door_name(const std::string& name, size_t index) {
    return std::format("{}_door{}", name, index);
}

void export_building(TreLibrary& library, const std::string& pob_path, const std::string& name,
                     const std::filesystem::path& out_dir, std::ostream& log) {
    const PortalLayout layout = parse_portal_layout(library.read(pob_path));
    log << std::format("  {}: {} cells, {} portals\n", pob_path, layout.cells.size(), layout.portals.size());
    std::filesystem::create_directories(out_dir);

    // SWBFO's changes to it, if any (swg/building_patch.h): its outside cut
    // open, cells added, doors made.
    const std::optional<BuildingPatch> patch = patch_building(library, pob_path, layout, log);

    Gltf gltf;
    GltfAssets assets(library, gltf, out_dir, log);
    core::BuildingCollision collision;
    gltf.nodes.push_back({.name = name});
    const auto add_cell = [&](const std::string& cell_name, const StaticMesh& drawn, const FloorMesh* floor, int c) {
        const int cell_node = int(gltf.nodes.size());
        gltf.nodes.push_back({.name = cell_name});
        gltf.nodes[0].children.push_back(cell_node);

        const int mesh = assets.add_static_mesh(drawn, cell_name);
        gltf.nodes.push_back({.name = cell_name + "_mesh", .mesh = mesh});
        gltf.nodes[size_t(cell_node)].children.push_back(int(gltf.nodes.size() - 1));

        if (floor != nullptr) {
            add_collision(collision, *floor, c);
            gltf.nodes.push_back({.name = cell_name + "_floor", .mesh = add_floor_mesh(gltf, *floor, cell_name + "_floor")});
            gltf.nodes[size_t(cell_node)].children.push_back(int(gltf.nodes.size() - 1));
            if (const int walls = add_wall_mesh(gltf, *floor, cell_name + "_walls"); walls >= 0) {
                gltf.nodes.push_back({.name = cell_name + "_walls", .mesh = walls});
                gltf.nodes[size_t(cell_node)].children.push_back(int(gltf.nodes.size() - 1));
            }
        }
    };
    for (size_t c = 0; c < layout.cells.size(); ++c) {
        const PortalLayout::Cell& cell = layout.cells[c];
        const bool patched = c == 0 && patch.has_value() && patch->has_outside;
        std::optional<FloorMesh> floor;
        if (patched) {
            floor = patch->outside_floor;
        } else if (patch && patch->floors.contains(c)) {
            floor = patch->floors.at(c);
        } else if (!cell.floor.empty()) {
            floor = parse_floor(library.read(cell.floor));
        }
        if (patched) {
            add_cell(cell.name, patch->outside, floor ? &*floor : nullptr, int(c));
        } else if (patch && patch->meshes.contains(c)) {
            add_cell(cell.name, patch->meshes.at(c), floor ? &*floor : nullptr, int(c));
        } else {
            const StaticMesh drawn = load_static_appearance(library, cell.appearance);
            // A cave's room's floor carried over its rock where it goes on
            // gently and level (admin report 379), as export-city's.
            if (floor && !(patch && patch->floors.contains(c))) {
                if (const double added = extend_cave_floor(*floor, drawn, layout, c, pob_path); added > 0) {
                    log << std::format("    {}: floor carried over {:.0f} m2 of drawn rock\n", cell.name, added);
                }
            }
            add_cell(cell.name, drawn, floor ? &*floor : nullptr, int(c));
        }
        // What of the room reaches out past the building's outside: drawn
        // only from inside (rendering/swg_building.gd's BEYOND).
        if (patch && patch->beyond.contains(c)) {
            const std::string beyond_name = cell.name + "_beyond";
            const int cell_node = gltf.nodes[0].children.back();  // (add_cell's)
            const int mesh = assets.add_static_mesh(patch->beyond.at(c), beyond_name);
            gltf.nodes.push_back({.name = beyond_name, .mesh = mesh});
            gltf.nodes[size_t(cell_node)].children.push_back(int(gltf.nodes.size() - 1));
        }
        log << std::format("    {}: {} ({} lights, {} portals)\n", cell.name, cell.appearance, cell.lights.size(),
                           cell.portals.size());
    }
    if (patch) {
        for (size_t i = 0; i < patch->cells.size(); ++i) {
            const BuildingPatch::Cell& cell = patch->cells[i];
            add_cell(cell.name, cell.mesh, &cell.floor, int(layout.cells.size() + i));
            log << std::format("    {}: added ({} lights, {} openings)\n", cell.name, cell.lights.size(),
                               cell.openings.size());
        }
        // Its doors, each a model of its own, as Galaxies' door styles' are.
        for (size_t i = 0; i < patch->doors.size(); ++i) {
            Gltf door_gltf;
            GltfAssets door_assets(library, door_gltf, out_dir, log);
            const std::string door_name = patched_door_name(name, i);
            door_gltf.nodes.push_back({.name = door_name, .mesh = door_assets.add_static_mesh(patch->doors[i].mesh, door_name)});
            door_gltf.scene_nodes = {0};
            door_gltf.write(out_dir / (door_name + ".gltf"));
        }
    }
    gltf.scene_nodes = {0};
    gltf.write(out_dir / (name + ".gltf"));
    core::save_building_collision(collision, out_dir / (name + ".collision"));
    log << std::format("  collision: {} floor triangles, {} walls\n", collision.floors.size(), collision.walls.size());

    std::ofstream sidecar(out_dir / (name + ".json"), std::ios::binary);
    sidecar << sidecar_json(layout, pob_path, patch ? &*patch : nullptr);
    if (!sidecar) {
        throw std::runtime_error("cannot write " + (out_dir / (name + ".json")).string());
    }
}

} // namespace swbfo::swg
