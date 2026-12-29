#include "swg/building_patch.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <map>
#include <ostream>
#include <set>

#include "swg/gltf_assets.h"

namespace swbfo::swg {

ConvexVolume ConvexVolume::prism(const std::vector<std::array<float, 2>>& polygon, float y0, float y1) {
    double area = 0;  // twice the signed area in x, z
    for (size_t i = 0; i < polygon.size(); ++i) {
        const auto& a = polygon[i];
        const auto& b = polygon[(i + 1) % polygon.size()];
        area += double(a[0]) * b[1] - double(b[0]) * a[1];
    }
    ConvexVolume volume;
    for (size_t i = 0; i < polygon.size(); ++i) {
        const auto& a = polygon[i];
        const auto& b = polygon[(i + 1) % polygon.size()];
        const float ex = b[0] - a[0], ez = b[1] - a[1];
        const Vec3 normal = normalized(area > 0 ? Vec3{ez, 0, -ex} : Vec3{-ez, 0, ex});
        volume.planes.push_back({normal, normal.x * a[0] + normal.z * a[1]});
    }
    volume.planes.push_back({{0, -1, 0}, -y0});
    volume.planes.push_back({{0, 1, 0}, y1});
    return volume;
}

namespace {

// A polygon's corner as it's cut: where it is, and what it carries.
struct Corner {
    Vec3 position;
    Vec3 normal;
    std::array<float, 2> uv{};
};

Corner between(const Corner& a, const Corner& b, float f) {
    return {a.position + (b.position - a.position) * f, normalized(a.normal + (b.normal - a.normal) * f),
            {a.uv[0] + (b.uv[0] - a.uv[0]) * f, a.uv[1] + (b.uv[1] - a.uv[1]) * f}};
}

constexpr float on_plane = 0.002f;  // m: a corner this near a plane is on it

float distance(const ConvexVolume::Plane& plane, Vec3 p) {
    return dot(plane.normal, p) - plane.offset;
}

// Splits a convex polygon by a plane into what's in front of it (outside the
// volume) and behind it. A polygon on the plane, or only touching it, goes
// whole to the side it's on (in front if it's on it).
void split(const std::vector<Corner>& polygon, const ConvexVolume::Plane& plane, std::vector<Corner>& front,
           std::vector<Corner>& back) {
    std::vector<float> d;
    bool any_front = false, any_back = false;
    for (const Corner& c : polygon) {
        d.push_back(distance(plane, c.position));
        any_front = any_front || d.back() > on_plane;
        any_back = any_back || d.back() < -on_plane;
    }
    if (!any_back) {
        front = polygon;
        return;
    }
    if (!any_front) {
        back = polygon;
        return;
    }
    for (size_t i = 0; i < polygon.size(); ++i) {
        const size_t j = (i + 1) % polygon.size();
        if (d[i] > on_plane) {
            front.push_back(polygon[i]);
        } else if (d[i] < -on_plane) {
            back.push_back(polygon[i]);
        } else {
            front.push_back(polygon[i]);
            back.push_back(polygon[i]);
        }
        if ((d[i] > on_plane && d[j] < -on_plane) || (d[i] < -on_plane && d[j] > on_plane)) {
            const Corner cut = between(polygon[i], polygon[j], d[i] / (d[i] - d[j]));
            front.push_back(cut);
            back.push_back(cut);
        }
    }
}

// Adds a convex polygon to a part as a fan of triangles, keeping its winding.
void add_polygon(StaticMesh::Part& part, std::vector<uint32_t>& indices, const std::vector<Corner>& polygon,
                 bool normals, bool uvs) {
    if (polygon.size() < 3) {
        return;
    }
    const uint32_t base = uint32_t(part.positions.size());
    for (const Corner& c : polygon) {
        part.positions.push_back(c.position);
        if (normals) part.normals.push_back(c.normal);
        if (uvs) part.uv.push_back(c.uv);
    }
    for (uint32_t i = 1; i + 1 < uint32_t(polygon.size()); ++i) {
        const Vec3 a = polygon[0].position, b = polygon[i].position, c = polygon[i + 1].position;
        if (length(cross(b - a, c - a)) < 1e-7f) {
            continue;  // a sliver the cut left along a plane
        }
        indices.insert(indices.end(), {base, base + i, base + i + 1});
    }
}

} // namespace

void cut_volume(StaticMesh& mesh, const ConvexVolume& volume, StaticMesh* removed) {
    for (StaticMesh::Part& part : mesh.parts) {
        const bool normals = part.normals.size() == part.positions.size();
        const bool uvs = part.uv.size() == part.positions.size();
        const auto corner = [&](uint32_t i) {
            return Corner{part.positions[i], normals ? part.normals[i] : Vec3{}, uvs ? part.uv[i] : std::array<float, 2>{}};
        };
        StaticMesh::Part cut{.shader = part.shader};
        std::vector<uint32_t> kept;
        const std::vector<uint32_t> indices = part.indices;
        for (size_t t = 0; t + 2 < indices.size(); t += 3) {
            const uint32_t a = indices[t], b = indices[t + 1], c = indices[t + 2];
            // Wholly in front of one plane: outside, as it is.
            const bool outside = std::any_of(volume.planes.begin(), volume.planes.end(), [&](const auto& plane) {
                return distance(plane, part.positions[a]) >= -on_plane &&
                       distance(plane, part.positions[b]) >= -on_plane && distance(plane, part.positions[c]) >= -on_plane;
            });
            if (outside) {
                kept.insert(kept.end(), {a, b, c});
                continue;
            }
            std::vector<Corner> inside{corner(a), corner(b), corner(c)};
            for (const ConvexVolume::Plane& plane : volume.planes) {
                std::vector<Corner> front, back;
                split(inside, plane, front, back);
                add_polygon(part, kept, front, normals, uvs);
                inside = std::move(back);
                if (inside.size() < 3) {
                    break;
                }
            }
            if (removed != nullptr) {
                add_polygon(cut, cut.indices, inside, normals, uvs);
            }
        }
        part.indices = std::move(kept);
        if (removed != nullptr && !cut.indices.empty()) {
            removed->parts.push_back(std::move(cut));
        }
    }
}

float open_floor_edge(FloorMesh& floor, Vec3 a, Vec3 b) {
    const float span = length(b - a);
    if (span < 1e-4f) {
        return 0;
    }
    const Vec3 along = (b - a) * (1 / span);
    constexpr float off_line = 0.05f;  // m an edge's ends may stray from the segment's line
    const auto from_line = [&](Vec3 v) {
        const Vec3 w = v - a;
        return length(w - along * dot(w, along));
    };
    float opened = 0;
    const size_t count = floor.triangles.size();
    for (size_t t = 0; t < count; ++t) {
        for (size_t k = 0; k < 3; ++k) {
            const FloorMesh::Triangle triangle = floor.triangles[t];
            if (triangle.neighbors[k] >= 0 || triangle.crossable[k]) {
                continue;
            }
            const size_t k1 = (k + 1) % 3, k2 = (k + 2) % 3;
            const Vec3 p = floor.vertices[triangle.corners[k]], q = floor.vertices[triangle.corners[k1]];
            if (from_line(p) > off_line || from_line(q) > off_line) {
                continue;
            }
            const float tp = dot(p - a, along), tq = dot(q - a, along);
            const float lo = std::max(std::min(tp, tq), 0.0f), hi = std::min(std::max(tp, tq), span);
            if (hi - lo < 0.01f || std::abs(tq - tp) < 1e-4f) {
                continue;
            }
            opened += hi - lo;
            // The open stretch, as fractions of the way from p to q.
            const float s1 = (tp < tq ? lo - tp : tp - hi) / std::abs(tq - tp);
            const float s2 = (tp < tq ? hi - tp : tp - lo) / std::abs(tq - tp);
            std::vector<float> stops{0};
            std::vector<bool> open;  // the stretch after each stop
            if (s1 > 0.001f) {
                stops.push_back(s1);
                open.push_back(false);
            }
            stops.push_back(s2 < 0.999f ? s2 : 1.0f);
            open.push_back(true);
            if (s2 < 0.999f) {
                stops.push_back(1);
                open.push_back(false);
            }
            if (stops.size() == 2) {
                floor.triangles[t].crossable[k] = true;  // the whole edge
                break;
            }
            // Split into a fan from the corner across the edge, keeping the
            // winding: each piece's first edge is a stretch of p-q; the last
            // piece keeps q's edge, the first the edge back to p.
            std::vector<uint32_t> at;
            for (const float s : stops) {
                if (s <= 0) {
                    at.push_back(triangle.corners[k]);
                } else if (s >= 1) {
                    at.push_back(triangle.corners[k1]);
                } else {
                    floor.vertices.push_back(p + (q - p) * s);
                    at.push_back(uint32_t(floor.vertices.size() - 1));
                }
            }
            for (size_t i = 0; i + 1 < at.size(); ++i) {
                FloorMesh::Triangle piece;
                piece.corners = {at[i], at[i + 1], triangle.corners[k2]};
                piece.neighbors = {-1, -1, -1};
                piece.crossable = {bool(open[i]), true, true};
                piece.portal = {-1, -1, -1};
                if (i + 2 == at.size()) {
                    piece.neighbors[1] = triangle.neighbors[k1];
                    piece.crossable[1] = triangle.crossable[k1];
                    piece.portal[1] = triangle.portal[k1];
                }
                if (i == 0) {
                    piece.neighbors[2] = triangle.neighbors[k2];
                    piece.crossable[2] = triangle.crossable[k2];
                    piece.portal[2] = triangle.portal[k2];
                    floor.triangles[t] = piece;
                } else {
                    floor.triangles.push_back(piece);
                }
            }
            break;
        }
    }
    return opened;
}

namespace {

// Galaxies' building space is glTF's mirrored in X; the numbers below were
// measured in glTF space (the exported .gltf), and go back as they're used.
Vec3 mirrored(Vec3 v) {
    return {-v.x, v.y, v.z};
}

ConvexVolume mirrored(ConvexVolume volume) {
    for (ConvexVolume::Plane& plane : volume.planes) {
        plane.normal.x = -plane.normal.x;
    }
    return volume;
}

// Builds a mesh in glTF space, faces counter-clockwise from their front, as
// SWG's: mirrored, which turns their winding too.
struct MeshBuilder {
    StaticMesh mesh;
    std::map<std::string, size_t> parts;

    StaticMesh::Part& part(const std::string& shader) {
        auto found = parts.find(shader);
        if (found == parts.end()) {
            found = parts.emplace(shader, mesh.parts.size()).first;
            mesh.parts.push_back({.shader = shader});
        }
        return mesh.parts[found->second];
    }

    // A flat convex face, turned to face `toward` (its corners' order is
    // reversed if they wind the other way).
    void face(const std::string& shader, std::vector<Vec3> corners, std::vector<std::array<float, 2>> uv, Vec3 toward) {
        Vec3 normal = normalized(cross(corners[1] - corners[0], corners[2] - corners[0]));
        if (dot(normal, toward) < 0) {
            std::reverse(corners.begin(), corners.end());
            std::reverse(uv.begin(), uv.end());
            normal = normal * -1;
        }
        StaticMesh::Part& p = part(shader);
        const uint32_t base = uint32_t(p.positions.size());
        for (size_t i = 0; i < corners.size(); ++i) {
            p.positions.push_back(mirrored(corners[i]));
            p.normals.push_back(mirrored(normal));
            p.uv.push_back(uv[i]);
        }
        for (uint32_t i = 1; i + 1 < uint32_t(corners.size()); ++i) {
            p.indices.insert(p.indices.end(), {base, base + i + 1, base + i});  // (mirrored: the other way)
        }
    }
};

// One of the starport's back gates and its tunnel, glTF space.
struct Gate {
    std::string cell;
    float x0, x1;  // the opening across the gate: its painted leaves' lower edge
    // The courtyard wall the tunnel comes out through: its end on x0's side
    // and on x1's (x, z), between a corner and a buttress.
    std::array<float, 2> wall0, wall1;
};

constexpr float gate_z = -74.0f;         // the back wall's gates' plane (their leaves at -74.01)
constexpr float gate_height = 5.33f;     // their lintel, where it's lowest
constexpr float tunnel_height = 6.0f;    // the tunnels' ceiling, as tall as the terminal halls
constexpr float wall_inset = 0.8f;       // m of courtyard wall left each side of the opening
constexpr float cut_floor = 0.01f;       // cuts start this high: the floors stay

// Galaxies' interior shaders the tunnels are dressed in: the terminal halls'.
struct Look {
    std::string base, panels[3], lights, floor, ceiling;
};

void add_tunnel(MeshBuilder& builder, const Look& look, const std::array<Vec3, 4>& corners) {
    // corners: the gate's two (x0's, x1's), then the courtyard opening's (x1's side, x0's).
    Vec3 middle{};
    for (const Vec3& c : corners) middle = middle + c * 0.25f;
    const auto at = [](Vec3 p, float y) { return Vec3{p.x, y, p.z}; };
    builder.face(look.floor, {corners[0], corners[1], corners[2], corners[3]},
                 {{{corners[0].x / 6, corners[0].z / 6}}, {{corners[1].x / 6, corners[1].z / 6}},
                  {{corners[2].x / 6, corners[2].z / 6}}, {{corners[3].x / 6, corners[3].z / 6}}},
                 {0, 1, 0});
    constexpr float ceiling_tile = 2.7f;
    std::vector<Vec3> ceiling;
    std::vector<std::array<float, 2>> ceiling_uv;
    for (const Vec3& c : corners) {
        ceiling.push_back(at(c, tunnel_height));
        ceiling_uv.push_back({c.x / ceiling_tile, c.z / ceiling_tile});
    }
    builder.face(look.ceiling, ceiling, ceiling_uv, {0, -1, 0});
    // Its two side walls: a base strip, panels (every fourth a light strip)
    // and a strip along the top, in 2.4 m bays as the halls' are.
    constexpr float base_top = 0.8f, panel_top = 5.6f, bay = 2.4f;
    for (const auto& [from, to] : {std::pair{corners[1], corners[2]}, std::pair{corners[3], corners[0]}}) {
        const float span = length(to - from);
        const int bays = std::max(1, int(std::lround(span / bay)));
        const Vec3 toward = middle - (from + to) * 0.5f;
        for (int i = 0; i < bays; ++i) {
            const Vec3 a = from + (to - from) * (float(i) / float(bays));
            const Vec3 b = from + (to - from) * (float(i + 1) / float(bays));
            const float u0 = float(i) * span / float(bays) / bay, u1 = float(i + 1) * span / float(bays) / bay;
            builder.face(look.base, {at(a, 0), at(b, 0), at(b, base_top), at(a, base_top)},
                         {{{u0, 1}}, {{u1, 1}}, {{u1, 1 - base_top / bay}}, {{u0, 1 - base_top / bay}}}, toward);
            const std::string& panel = i % 4 == 3 ? look.lights : look.panels[(i - i / 4) % 3];
            builder.face(panel, {at(a, base_top), at(b, base_top), at(b, panel_top), at(a, panel_top)},
                         {{{0, 2}}, {{1, 2}}, {{1, 0}}, {{0, 0}}}, toward);
            builder.face(look.base, {at(a, panel_top), at(b, panel_top), at(b, tunnel_height), at(a, tunnel_height)},
                         {{{u0, (tunnel_height - panel_top) / bay}}, {{u1, (tunnel_height - panel_top) / bay}},
                          {{u1, 0}}, {{u0, 0}}},
                         toward);
        }
    }
    // Over the gate, from its lintel up to the ceiling, a hand in front of
    // its leaves (which slide up behind it).
    const float z = gate_z + 0.1f;
    const auto x_at = [&](Vec3 p, Vec3 q) { return p.x + (q.x - p.x) * (z - p.z) / (q.z - p.z); };
    const float xl = x_at(corners[0], corners[3]), xr = x_at(corners[1], corners[2]);
    builder.face(look.base, {{xl, gate_height, z}, {xr, gate_height, z}, {xr, tunnel_height, z}, {xl, tunnel_height, z}},
                 {{{xl / bay, (tunnel_height - gate_height) / bay}}, {{xr / bay, (tunnel_height - gate_height) / bay}},
                  {{xr / bay, 0}}, {{xl / bay, 0}}},
                 {0, 0, 1});
}

// The tunnel's floor (SWG space): the gate's edge and the courtyard's
// crossable, its sides walls.
FloorMesh tunnel_floor(const std::array<Vec3, 4>& corners) {
    FloorMesh floor;
    for (const Vec3& c : corners) floor.vertices.push_back(mirrored(c));
    FloorMesh::Triangle first, second;
    first.corners = {0, 1, 2};  // gate edge, x1's wall, the diagonal
    first.neighbors = {-1, -1, 1};
    first.crossable = {true, false, true};
    first.portal = {-1, -1, -1};
    second.corners = {0, 2, 3};  // the diagonal, the courtyard's edge, x0's wall
    second.neighbors = {0, -1, -1};
    second.crossable = {true, true, false};
    second.portal = {-1, -1, -1};
    floor.triangles = {first, second};
    return floor;
}

PortalLayout::Light point_light(Vec3 at, float r, float g, float b) {
    PortalLayout::Light light;
    light.kind = PortalLayout::Light::Kind::point;
    light.diffuse = {1, r, g, b};
    light.transform = Mat4::from_rotation_translation({1, 0, 0, 0}, mirrored(at));
    light.attenuation = {0, 1, 0};  // as the terminal halls' lamps
    return light;
}

std::optional<BuildingPatch> patch_starport(TreLibrary& library, const PortalLayout& layout, std::ostream& log) {
    if (layout.cells.empty() || layout.cells[0].floor.empty()) {
        log << "  starport patch: no outside floor; left as Galaxies made it\n";
        return std::nullopt;
    }
    Look look;
    const std::map<std::string, std::string*> wanted{
        {"spaceport_metl_base_cs8", &look.base},           {"spaceport_metl_panel2_cs8", &look.panels[0]},
        {"spaceport_metl_panel4_cs8", &look.panels[1]},     {"spaceport_metl_panel5_cs8", &look.panels[2]},
        {"spaceport_luma_lightstrip2_cs8", &look.lights},  {"intr_tech_floor_c_cs8", &look.floor},
        {"intr_tech_ceilingb_cs8", &look.ceiling}};
    std::set<std::string> missing;
    for (const auto& [stem, _] : wanted) missing.insert(stem);
    for (size_t c = 1; c < layout.cells.size() && !missing.empty(); ++c) {
        for (const StaticMesh::Part& part : load_static_appearance(library, layout.cells[c].appearance).parts) {
            const std::string stem = std::filesystem::path(part.shader).stem().string();
            if (missing.erase(stem) > 0) {
                *wanted.at(stem) = part.shader;
            }
        }
    }
    if (!missing.empty()) {
        log << std::format("  starport patch: {} of its halls' shaders not found ({}...); left as Galaxies made it\n",
                           missing.size(), *missing.begin());
        return std::nullopt;
    }

    BuildingPatch patch;
    patch.has_outside = true;
    patch.outside = load_static_appearance(library, layout.cells[0].appearance);
    patch.outside_floor = parse_floor(library.read(layout.cells[0].floor));
    // The halls' rig (their parallel and ambient lights), lamps of its own.
    std::vector<PortalLayout::Light> rig;
    for (size_t c = 1; c < layout.cells.size() && rig.empty(); ++c) {
        for (const PortalLayout::Light& light : layout.cells[c].lights) {
            if (light.kind != PortalLayout::Light::Kind::point) rig.push_back(light);
        }
    }
    const Gate gates[] = {{"gate_tunnel_west", -47.30f, -36.28f, {-39.84f, -32.59f}, {-32.72f, -39.73f}},
                          {"gate_tunnel_east", 34.49f, 45.51f, {32.59f, -39.84f}, {39.73f, -32.72f}}};
    for (const Gate& gate : gates) {
        const Vec3 w0{gate.wall0[0], 0, gate.wall0[1]}, w1{gate.wall1[0], 0, gate.wall1[1]};
        const Vec3 along = normalized(w1 - w0);
        const Vec3 o0 = w0 + along * wall_inset, o1 = w1 - along * wall_inset;  // the courtyard opening
        const std::array<Vec3, 4> corners{Vec3{gate.x0, 0, gate_z}, Vec3{gate.x1, 0, gate_z}, o1, o0};

        // The gate's leaves, where they cover the opening: its door.
        StaticMesh cut;
        cut_volume(patch.outside,
                   mirrored(ConvexVolume::prism({{gate.x0, gate_z - 0.3f}, {gate.x1, gate_z - 0.3f},
                                                 {gate.x1, gate_z + 0.05f}, {gate.x0, gate_z + 0.05f}},
                                                cut_floor, gate_height)),
                   &cut);
        BuildingPatch::Door door;
        door.origin = mirrored(Vec3{(gate.x0 + gate.x1) / 2, 0, gate_z});
        door.slide = {0, gate_height + 0.12f, 0};
        door.open_time = 1.5f;
        door.close_time = 2.0f;
        door.radius = 8;
        size_t leaves = 0;
        for (StaticMesh::Part& part : cut.parts) {
            if (part.shader.find("jabba_frontdoor") == std::string::npos) {
                continue;  // (nothing else stands in a gate)
            }
            // Around its origin, and its back too, a hair behind, for the tunnel's side.
            const size_t front = part.positions.size();
            for (size_t i = 0; i < front; ++i) {
                part.positions[i] = part.positions[i] - door.origin;
                part.positions.push_back(part.positions[i] + Vec3{0, 0, 0.02f});
                if (!part.normals.empty()) part.normals.push_back(part.normals[i] * -1);
                if (!part.uv.empty()) part.uv.push_back(part.uv[i]);
            }
            const size_t triangles = part.indices.size();
            for (size_t i = 0; i + 2 < triangles; i += 3) {
                part.indices.insert(part.indices.end(), {uint32_t(part.indices[i] + front), uint32_t(part.indices[i + 2] + front),
                                                         uint32_t(part.indices[i + 1] + front)});
            }
            leaves += triangles / 3;
            door.mesh.parts.push_back(std::move(part));
        }
        if (leaves == 0) {
            log << std::format("  starport patch: {}: no painted leaves in its gate\n", gate.cell);
        } else {
            patch.doors.push_back(std::move(door));
        }

        // The tunnel, through what lies inside the building where the tower
        // and its body overlap (their hidden walls), and through the courtyard wall.
        std::vector<std::array<float, 2>> outline;
        for (const Vec3& c : corners) outline.push_back({c.x, c.z});
        cut_volume(patch.outside, mirrored(ConvexVolume::prism(outline, cut_floor, tunnel_height)));
        Vec3 into_courtyard{-along.z, 0, along.x};
        if (dot(into_courtyard, (o0 + o1) * 0.5f - (corners[0] + corners[1]) * 0.5f) < 0) {
            into_courtyard = into_courtyard * -1;
        }
        const Vec3 i0 = o0 - into_courtyard * 0.5f, i1 = o1 - into_courtyard * 0.5f;
        const Vec3 c0 = o0 + into_courtyard * 0.8f, c1 = o1 + into_courtyard * 0.8f;
        cut_volume(patch.outside, mirrored(ConvexVolume::prism({{i0.x, i0.z}, {i1.x, i1.z}, {c1.x, c1.z}, {c0.x, c0.z}},
                                                               cut_floor, tunnel_height)));

        const float at_gate = open_floor_edge(patch.outside_floor, mirrored(corners[0]), mirrored(corners[1]));
        const float at_courtyard = open_floor_edge(patch.outside_floor, mirrored(o0), mirrored(o1));
        log << std::format("  starport patch: {}: door of {} triangles; outside floor opened {:.2f} m at the gate, "
                           "{:.2f} m at the courtyard\n",
                           gate.cell, leaves, at_gate, at_courtyard);
        if (std::abs(at_gate - (gate.x1 - gate.x0)) > 0.1f || std::abs(at_courtyard - length(o1 - o0)) > 0.1f) {
            log << std::format("  starport patch: {}: expected {:.2f} and {:.2f} m: its walls there stay\n", gate.cell,
                               gate.x1 - gate.x0, length(o1 - o0));
        }

        BuildingPatch::Cell cell;
        cell.name = gate.cell;
        MeshBuilder builder;
        add_tunnel(builder, look, corners);
        cell.mesh = std::move(builder.mesh);
        cell.floor = tunnel_floor(corners);
        cell.lights = rig;
        const Vec3 gate_middle = (corners[0] + corners[1]) * 0.5f, courtyard_middle = (o0 + o1) * 0.5f;
        constexpr int lamps = 4;
        for (int i = 0; i < lamps; ++i) {
            const Vec3 p = gate_middle + (courtyard_middle - gate_middle) * ((float(i) + 0.5f) / lamps);
            cell.lights.push_back(point_light({p.x, tunnel_height - 0.5f, p.z}, 2.2f, 2.1f, 1.6f));
        }
        for (const auto& [a, b, top] : {std::tuple{corners[0], corners[1], gate_height}, std::tuple{o0, o1, tunnel_height}}) {
            cell.openings.push_back({mirrored(a), mirrored(b), mirrored(Vec3{b.x, top, b.z}), mirrored(Vec3{a.x, top, a.z})});
        }
        patch.cells.push_back(std::move(cell));
    }
    return patch;
}

// The Geonosian Bio-Lab (docs/DUNGEONS.md, D2). A sill crosses the way into
// its end cave (largeendcave, the Acklay's), flat on top 0.77 m over the
// floor, and its corridor side rises at 55.7 degrees, past the 55 we walk up
// (Galaxies' movement followed a floor at any slope): nobody got in. Its top
// comes down 0.25 m, which makes that side 45 degrees. Its drawn sill stays.
std::optional<BuildingPatch> patch_bio_lab(TreLibrary& library, const PortalLayout& layout, std::ostream& log) {
    for (size_t c = 0; c < layout.cells.size(); ++c) {
        if (layout.cells[c].name != "largeendcave" || layout.cells[c].floor.empty()) {
            continue;
        }
        FloorMesh floor = parse_floor(library.read(layout.cells[c].floor));
        constexpr float top = -33.376f;     // its top's height, building space
        constexpr float lowered = 0.25f;    // m
        constexpr float at_x = 62.44f, at_z = -329.4f;  // its middle
        int moved = 0;
        for (Vec3& v : floor.vertices) {
            if (std::abs(v.y - top) < 0.01f && std::hypot(v.x - at_x, v.z - at_z) < 2.0f) {
                v.y -= lowered;
                ++moved;
            }
        }
        if (moved != 8) {
            log << std::format("  bio-lab patch: largeendcave's sill has {} corners where 8 were expected; left as "
                               "Galaxies made it\n",
                               moved);
            return std::nullopt;
        }
        log << std::format("  bio-lab patch: largeendcave's sill lowered {:.2f} m\n", lowered);
        BuildingPatch patch;
        patch.floors.emplace(c, std::move(floor));
        return patch;
    }
    log << "  bio-lab patch: no largeendcave floor; left as Galaxies made it\n";
    return std::nullopt;
}

// The Lucky Despot (Mos Eisley's, Tatooine's others too): its gangway, up
// from the yard to the deck 9 m over it, has walls along both sides, its
// outside floor's edges that can't be crossed (bug report 138: invisible
// walls on the sides of the ramp). They open, so anyone may step or jump off
// its sides; the deck at its top keeps its own. Its drawn ramp has no rail.
std::optional<BuildingPatch> patch_lucky_despot(TreLibrary& library, const PortalLayout& layout, std::ostream& log) {
    if (layout.cells.empty() || layout.cells[0].floor.empty()) {
        log << "  lucky despot patch: no outside floor; left as Galaxies made it\n";
        return std::nullopt;
    }
    BuildingPatch patch;
    patch.has_outside = true;
    patch.outside = load_static_appearance(library, layout.cells[0].appearance);
    patch.outside_floor = parse_floor(library.read(layout.cells[0].floor));
    // The gangway's two sides, from the yard (y 0) up to the deck (y 9.02),
    // building space, as Galaxies' floor has them.
    const std::array<std::array<Vec3, 4>, 2> sides{{
        {Vec3{-49.86f, 0.0f, 21.13f}, Vec3{-44.76f, 2.02f, 25.68f}, Vec3{-32.92f, 4.02f, 28.60f}, Vec3{-19.00f, 9.02f, 29.60f}},
        {Vec3{-46.15f, 0.0f, 17.85f}, Vec3{-42.00f, 2.02f, 22.00f}, Vec3{-32.00f, 4.02f, 24.00f}, Vec3{-18.94f, 9.02f, 25.00f}},
    }};
    float opened = 0, expected = 0;
    for (const auto& side : sides) {
        for (size_t i = 0; i + 1 < side.size(); ++i) {
            expected += length(side[i + 1] - side[i]);
            opened += open_floor_edge(patch.outside_floor, side[i], side[i + 1]);
        }
    }
    if (std::abs(opened - expected) > 0.1f) {
        log << std::format("  lucky despot patch: its gangway's sides opened {:.2f} m of {:.2f}; left as Galaxies made "
                           "it\n",
                           opened, expected);
        return std::nullopt;
    }
    log << std::format("  lucky despot patch: its gangway's sides opened ({:.2f} m)\n", opened);
    return patch;
}

// The guild theaters (Tatooine's, Corellia's and Naboo's: one layout, each
// its own outside): their backstage reaches 3.2 m out past the building's
// back wall (glTF x -27.83) along its last 15 m, and the side backstage
// into and over the round tower beside it. Galaxies drew none of that from
// outside, but ours drew it in the street (bug report 228, Mos Eisley's
// theater): the backstage's floor, a slab 1.5 m up with its trim, hung
// beside the wall, its ceiling over it. What of those rooms lies past that
// wall is drawn only from inside the building now; the rooms, their floors
// and their collision stay as Galaxies made them.
std::optional<BuildingPatch> patch_theater(TreLibrary& library, const PortalLayout& layout, std::ostream& log) {
    constexpr float back_wall_x = -27.83f;  // glTF space, from z -22 to 77.3
    if (layout.cells.size() < 2) {
        log << "  theater patch: no rooms; left as Galaxies made it\n";
        return std::nullopt;
    }
    // Its outside's back wall, where it's expected: its back corner.
    bool wall = false;
    for (const StaticMesh::Part& part : load_static_appearance(library, layout.cells[0].appearance).parts) {
        for (const Vec3& v : part.positions) {
            const Vec3 at = mirrored(v);
            wall = wall || (std::abs(at.x - back_wall_x) < 0.02f && std::abs(at.z - 77.3f) < 0.1f && at.y > 8);
        }
    }
    if (!wall) {
        log << "  theater patch: its back wall isn't at x -27.83; left as Galaxies made it\n";
        return std::nullopt;
    }
    // Past the wall, round the backstage rooms (no other room comes past x -27.1).
    const ConvexVolume past = mirrored(ConvexVolume::prism(
        {{-45.0f, 40.0f}, {back_wall_x, 40.0f}, {back_wall_x, 85.0f}, {-45.0f, 85.0f}}, -5.0f, 30.0f));
    BuildingPatch patch;
    std::string cut;
    for (size_t c = 1; c < layout.cells.size(); ++c) {
        StaticMesh mesh = load_static_appearance(library, layout.cells[c].appearance);
        StaticMesh beyond;
        cut_volume(mesh, past, &beyond);
        if (beyond.parts.empty()) {
            continue;
        }
        cut += (cut.empty() ? "" : ", ") + layout.cells[c].name;
        patch.meshes.emplace(c, std::move(mesh));
        patch.beyond.emplace(c, std::move(beyond));
    }
    if (cut != "side_backstage, backstage") {
        log << std::format("  theater patch: rooms past its back wall were {}, not the backstage's; left as Galaxies "
                           "made it\n",
                           cut.empty() ? "none" : cut);
        return std::nullopt;
    }
    log << std::format("  theater patch: {} drawn past its back wall only from inside\n", cut);
    return patch;
}

// The Imperial guard houses (one layout: Talus's Imperial Outpost's six,
// Lok's four, Dantooine's two, one each on Corellia, Dathomir, Naboo,
// Tatooine and Yavin 4, Mos Eisley's among them): their
// roof, 7 m up, has a counter along its north-west and south-west sides
// and the corner between, 0.9 m high under the lookout's window, and the
// roof floor's edges along it, which can't be crossed, stood as walls. Fitted
// to what's drawn (fit_to_drawn) only a strip of them was left, 1.5 to 2 m
// over the roof, in front of the window: anyone could jump over it onto the
// counter, but standing there it was at their chest, with the window's top
// over their head, and getting back down took a jump straight up in a gap
// 0.6 m wide (a player's report, 2026-12-29, report 353: "in the towers along
// the edge of the settlement you can jump up onto the counters that line the
// top but have difficulty getting back down - almost got stuck"). Those
// edges open: the counter, as drawn, is jumped onto and stepped off, its
// front and the parapet behind it stopping bodies as the building's outside
// does (building_shell).
std::optional<BuildingPatch> patch_guard_house(TreLibrary& library, const PortalLayout& layout, std::ostream& log) {
    if (layout.cells.empty() || layout.cells[0].floor.empty()) {
        log << "  guard house patch: no outside floor; left as Galaxies made it\n";
        return std::nullopt;
    }
    BuildingPatch patch;
    patch.has_outside = true;
    patch.outside = load_static_appearance(library, layout.cells[0].appearance);
    patch.outside_floor = parse_floor(library.read(layout.cells[0].floor));
    // The roof floor's edges along the counter (y 7.01), building space, as
    // Galaxies' floor has them: the south-west side, the corner, the
    // north-west side.
    const std::array<Vec3, 4> counter{Vec3{-5.89f, 7.01f, -6.5f}, Vec3{-5.89f, 7.01f, 3.97f},
                                      Vec3{-3.95f, 7.01f, 5.91f}, Vec3{6.5f, 7.01f, 5.91f}};
    float opened = 0, expected = 0;
    for (size_t i = 0; i + 1 < counter.size(); ++i) {
        expected += length(counter[i + 1] - counter[i]);
        opened += open_floor_edge(patch.outside_floor, counter[i], counter[i + 1]);
    }
    if (std::abs(opened - expected) > 0.1f) {
        log << std::format("  guard house patch: its roof's edges along the counter opened {:.2f} m of {:.2f}; left as "
                           "Galaxies made it\n",
                           opened, expected);
        return std::nullopt;
    }
    log << std::format("  guard house patch: its roof's edges along the counter opened ({:.2f} m)\n", opened);
    return patch;
}

} // namespace

std::optional<BuildingPatch> patch_building(TreLibrary& library, const std::string& pob_path,
                                            const PortalLayout& layout, std::ostream& log) {
    if (std::filesystem::path(pob_path).filename() == "mun_tato_starport_s01_u01.pob") {
        return patch_starport(library, layout, log);
    }
    if (std::filesystem::path(pob_path).filename() == "poi_all_bunker_mad_bio_s01.pob") {
        return patch_bio_lab(library, layout, log);
    }
    if (std::filesystem::path(pob_path).filename() == "thm_tato_lucky_despot.pob") {
        return patch_lucky_despot(library, layout, log);
    }
    if (std::filesystem::path(pob_path).filename() == "mun_all_military_base_guard_house_impl_s01.pob") {
        return patch_guard_house(library, layout, log);
    }
    if (const std::string file = std::filesystem::path(pob_path).filename().string();
        file == "mun_tato_guild_theater_s01.pob" || file == "mun_corl_guild_theater_s01.pob" ||
        file == "mun_nboo_guild_theater_s01.pob") {
        return patch_theater(library, layout, log);
    }
    return std::nullopt;
}

} // namespace swbfo::swg
