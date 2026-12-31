#include "swg/portal_layout.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>

#include "swg/iff.h"

namespace swbfo::swg {
namespace {

Vec3 read_vec3(IffReader& r) {
    const float x = r.f32(), y = r.f32();
    return {x, y, r.f32()};
}

// 3x4 row-major rotation + translation.
Mat4 read_transform(IffReader& r) {
    Mat4 m;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 4; ++column) {
            m.at(row, column) = r.f32();
        }
    }
    return m;
}

const IffNode& version_of(const IffNode& node) {
    for (const IffNode& child : node.children) {
        if (child.form) {
            return child;
        }
    }
    throw std::runtime_error("'" + node.tag + "' has no version form");
}

// A portal polygon: a PRTL chunk (count + vertices), or an IDTL form whose
// vertices are used in order.
std::vector<Vec3> parse_portal_polygon(const IffNode& node) {
    std::vector<Vec3> polygon;
    if (!node.form && node.tag == "PRTL") {
        IffReader r(node.data);
        const int32_t count = r.i32();
        for (int32_t i = 0; i < count; ++i) {
            polygon.push_back(read_vec3(r));
        }
    } else if (node.form && node.tag == "IDTL") {
        IffReader r(version_of(node).expect("VERT").data);
        while (r.remaining() >= 12) {
            polygon.push_back(read_vec3(r));
        }
    } else {
        throw std::runtime_error("unexpected portal chunk '" + node.tag + "'");
    }
    return polygon;
}

PortalLayout::CellPortal parse_cell_portal(const IffNode& prtl) {
    // PRTL -> a version chunk. 0005 adds a leading byte to 0004 (always 0 in
    // the reference set; ignored).
    const IffNode* data = prtl.child("0004");
    const IffNode* data5 = prtl.child("0005");
    if ((!data || data->form) && (!data5 || data5->form)) {
        throw std::runtime_error("unsupported cell portal version");
    }
    IffReader r(data ? data->data : data5->data);
    PortalLayout::CellPortal portal;
    if (!data) {
        r.u8();
    }
    portal.passable = r.u8() != 0;
    portal.portal = r.i32();
    portal.clockwise = r.u8() != 0;
    portal.target_cell = r.i32();
    portal.door_style = r.cstring();
    portal.has_door_hardpoint = r.u8() != 0;
    portal.door_transform = read_transform(r);
    return portal;
}

std::vector<PortalLayout::Light> parse_lights(const IffNode& lght) {
    IffReader r(lght.data);
    std::vector<PortalLayout::Light> lights(size_t(std::max(r.i32(), 0)));
    for (PortalLayout::Light& light : lights) {
        light.kind = PortalLayout::Light::Kind(r.u8());
        for (float& v : light.diffuse) {
            v = r.f32();
        }
        for (float& v : light.specular) {
            v = r.f32();
        }
        light.transform = read_transform(r);
        for (float& v : light.attenuation) {
            v = r.f32();
        }
    }
    return lights;
}

PortalLayout::Cell parse_cell(const IffNode& cell_form) {
    // 0004 and 0005 share the DATA layout; 0005 adds a collision form.
    const IffNode& version = version_of(cell_form);
    if (version.tag != "0004" && version.tag != "0005") {
        throw std::runtime_error("unsupported cell version " + version.tag);
    }
    IffReader r(version.expect("DATA").data);
    PortalLayout::Cell cell;
    const int32_t portal_count = r.i32();
    cell.can_see_parent = r.u8() != 0;
    cell.name = r.cstring();
    cell.appearance = r.cstring();
    // Without a floor, the floor path may be empty or missing entirely.
    const bool has_floor = r.u8() != 0;
    const std::string floor = has_floor || r.remaining() > 0 ? r.cstring() : std::string();
    if (has_floor) {
        cell.floor = floor;
    }
    for (const IffNode* prtl : version.children_with("PRTL")) {
        if (prtl->form) {
            cell.portals.push_back(parse_cell_portal(*prtl));
        }
    }
    if (int32_t(cell.portals.size()) != portal_count) {
        throw std::runtime_error("cell '" + cell.name + "': portal count mismatch");
    }
    if (const IffNode* lght = version.child("LGHT")) {
        cell.lights = parse_lights(*lght);
    }
    return cell;
}

} // namespace

Mat4 doorway_door_transform(const std::vector<Vec3>& polygon) {
    Mat4 out;
    if (polygon.empty()) return out;
    Vec3 middle{}, normal{};
    float bottom = polygon[0].y;
    for (size_t i = 0; i < polygon.size(); ++i) {
        middle = middle + polygon[i];
        normal = normal + cross(polygon[i], polygon[(i + 1) % polygon.size()]);
        bottom = std::min(bottom, polygon[i].y);
    }
    middle = middle * (1.0f / float(polygon.size()));
    Vec3 z = normalized(Vec3{normal.x, 0, normal.z});
    if (z.z < -1e-3f || (std::abs(z.z) <= 1e-3f && z.x > 0)) z = z * -1.0f;
    const Vec3 y{0, 1, 0};
    const Vec3 x = cross(y, z);
    for (int r = 0; r < 3; ++r) {
        out.at(r, 0) = r == 0 ? x.x : r == 1 ? x.y : x.z;
        out.at(r, 1) = r == 0 ? y.x : r == 1 ? y.y : y.z;
        out.at(r, 2) = r == 0 ? z.x : r == 1 ? z.y : z.z;
    }
    out.at(0, 3) = middle.x;
    out.at(1, 3) = bottom - 0.2f;
    out.at(2, 3) = middle.z;
    return out;
}

PortalLayout parse_portal_layout(std::span<const uint8_t> bytes) {
    const IffNode root = parse_iff_root(bytes);
    if (root.tag != "PRTO") {
        throw std::runtime_error("not a portal layout (" + root.tag + ")");
    }
    const IffNode& version = version_of(root);
    if (version.tag != "0003" && version.tag != "0004") {
        throw std::runtime_error("unsupported portal layout version " + version.tag);
    }
    IffReader counts(version.expect("DATA").data);
    const int32_t portal_count = counts.i32();
    const int32_t cell_count = counts.i32();

    PortalLayout layout;
    for (const IffNode& portal : version.expect("PRTS").children) {
        layout.portals.push_back(parse_portal_polygon(portal));
    }
    for (const IffNode* cell : version.expect("CELS").children_with("CELL")) {
        layout.cells.push_back(parse_cell(*cell));
    }
    if (int32_t(layout.portals.size()) != portal_count || int32_t(layout.cells.size()) != cell_count) {
        throw std::runtime_error("portal layout: portal or cell count mismatch");
    }
    for (const PortalLayout::Cell& cell : layout.cells) {
        for (const PortalLayout::CellPortal& portal : cell.portals) {
            if (portal.portal < 0 || portal.portal >= portal_count || portal.target_cell < 0 ||
                portal.target_cell >= cell_count) {
                throw std::runtime_error("cell '" + cell.name + "': portal reference out of range");
            }
        }
    }
    return layout;
}

FloorMesh parse_floor(std::span<const uint8_t> bytes) {
    const IffNode root = parse_iff_root(bytes);
    if (root.tag != "FLOR") {
        throw std::runtime_error("not a floor (" + root.tag + ")");
    }
    const IffNode& version = version_of(root);
    if (version.tag != "0003" && version.tag != "0004" && version.tag != "0005" && version.tag != "0006") {
        throw std::runtime_error("unsupported floor version " + version.tag);
    }
    // 0006 prefixes VERT and TRIS with counts; older versions don't.
    const size_t prefix = version.tag == "0006" ? 4 : 0;
    FloorMesh floor;
    const std::span<const uint8_t> vert = version.expect("VERT").data;
    if (vert.size() < prefix || (vert.size() - prefix) % 12 != 0) {
        throw std::runtime_error("floor: unexpected vertex data size");
    }
    IffReader vertices(vert.subspan(prefix));
    floor.vertices.resize((vert.size() - prefix) / 12);
    for (Vec3& v : floor.vertices) {
        v = read_vec3(vertices);
    }

    // TRIS: 60-byte records: corners (3 x i32), the triangle's own index,
    // neighbors (3 x i32), normal (3 x f32), edge types (3 x u8; 0 uncrossable,
    // 1 crossable), a fallthrough flag (u8), a part tag (i32), and portal ids
    // (3 x i32). Edge semantics were checked on the Mos Eisley cantina: every
    // edge with a neighbor is crossable; on the boundary, exactly one edge per
    // cell portal is crossable and carries that portal's index.
    constexpr size_t record_size = 60;
    const std::span<const uint8_t> tris = version.expect("TRIS").data;
    if (tris.size() < prefix || (tris.size() - prefix) % record_size != 0) {
        throw std::runtime_error("floor: unexpected triangle record size");
    }
    const size_t count = (tris.size() - prefix) / record_size;
    for (size_t i = 0; i < count; ++i) {
        IffReader r(tris.subspan(prefix + i * record_size, record_size));
        FloorMesh::Triangle triangle;
        for (uint32_t& corner : triangle.corners) {
            const int32_t index = r.i32();
            if (index < 0 || size_t(index) >= floor.vertices.size()) {
                throw std::runtime_error("floor: vertex index out of range");
            }
            corner = uint32_t(index);
        }
        r.i32();  // own index
        for (int32_t& neighbor : triangle.neighbors) {
            neighbor = r.i32();
            if (neighbor >= int32_t(count)) {
                throw std::runtime_error("floor: neighbor index out of range");
            }
        }
        r.f32();
        r.f32();
        r.f32();  // normal
        for (bool& crossable : triangle.crossable) {
            crossable = r.u8() != 0;
        }
        r.u8();   // fallthrough
        r.i32();  // part tag
        for (int32_t& portal : triangle.portal) {
            portal = r.i32();
        }
        // A doorway edge is crossable whatever its type says: versions
        // before 0006 mark it by its portal id alone (of the archives'
        // floors, 0006 flags all 13050 crossable; 0003-0005 42 of 2401, so
        // the Corellia cantina's front door was a wall).
        for (size_t k = 0; k < 3; ++k) {
            if (triangle.neighbors[k] < 0 && triangle.portal[k] >= 0) {
                triangle.crossable[k] = true;
            }
        }
        floor.triangles.push_back(triangle);
    }
    return floor;
}

std::vector<std::array<Vec3, 2>> floor_walls(const FloorMesh& floor) {
    std::vector<std::array<Vec3, 2>> walls;
    for (const FloorMesh::Triangle& t : floor.triangles) {
        for (size_t k = 0; k < 3; ++k) {
            if (t.neighbors[k] < 0 && !t.crossable[k]) {
                walls.push_back({floor.vertices[t.corners[k]], floor.vertices[t.corners[(k + 1) % 3]]});
            }
        }
    }
    return walls;
}

float wall_height_below(const FloorMesh& floor, Vec3 a, Vec3 b, float most) {
    constexpr float above = 0.3f;  // a floor this near over the edge is its own, or a step
    constexpr float gap = 0.05f;   // how far under the floor over it a wall stops
    // A floor over this near beside the edge counts: a ramp's side often
    // stops just short of the wall under it, and a body (0.3 m round) on a
    // ramp over a wall is stopped by it unless the wall's top is under its
    // feet on the ramp's low side too.
    constexpr float reach = 0.45f;
    float height = most;
    // Across the edge, seen from above.
    float ax = -(b.z - a.z), az = b.x - a.x;
    const float length = std::sqrt(ax * ax + az * az);
    if (length < 1e-6f) return height;
    ax *= reach / length;
    az *= reach / length;
    for (int s = 0; s < 7 * 3; ++s) {  // along it, short of its ends (which may be the floor's own corners), on it and to each side
        const float f = float(s / 3 + 1) / 8.0f;
        const float side = float(s % 3) - 1.0f;
        Vec3 p = a + (b - a) * f;
        p.x += ax * side;
        p.z += az * side;
        // (Galaxies' floor's own: not one put in over the drawn rock.)
        for (size_t i = 0; i < std::min(floor.triangles.size(), floor.drawn_from); ++i) {
            const FloorMesh::Triangle& t = floor.triangles[i];
            const Vec3& u = floor.vertices[t.corners[0]];
            const Vec3& v = floor.vertices[t.corners[1]];
            const Vec3& w = floor.vertices[t.corners[2]];
            // p under the triangle (seen from above), and the triangle's height there.
            const float d = (v.z - w.z) * (u.x - w.x) + (w.x - v.x) * (u.z - w.z);
            if (std::abs(d) < 1e-6f) continue;
            const float l0 = ((v.z - w.z) * (p.x - w.x) + (w.x - v.x) * (p.z - w.z)) / d;
            const float l1 = ((w.z - u.z) * (p.x - w.x) + (u.x - w.x) * (p.z - w.z)) / d;
            const float l2 = 1.0f - l0 - l1;
            if (l0 < -1e-4f || l1 < -1e-4f || l2 < -1e-4f) continue;
            const float over = l0 * u.y + l1 * v.y + l2 * w.y - p.y;
            if (over > above && over - gap < height) height = std::max(above, over - gap);
        }
    }
    return height;
}

namespace {

// Piece i of `count` along a-b, as wall_pieces_below cuts an edge.
std::pair<Vec3, Vec3> piece_of(Vec3 a, Vec3 b, int i, int count) {
    const Vec3 p = a + (b - a) * (float(i) / float(count));
    const Vec3 q = i + 1 == count ? b : a + (b - a) * (float(i + 1) / float(count));
    return {p, q};
}

// A piece's key in FloorMesh::open_pieces: its middle to the millimetre.
std::array<int32_t, 3> piece_key(Vec3 p, Vec3 q) {
    const Vec3 m = (p + q) * 0.5f;
    return {int32_t(std::lround(m.x * 1000)), int32_t(std::lround(m.y * 1000)), int32_t(std::lround(m.z * 1000))};
}

constexpr float wall_piece_longest = 0.25f;  // a piece's length at most, under a body's width

int piece_count(Vec3 a, Vec3 b) {
    return int(std::ceil(std::hypot(b.x - a.x, b.z - a.z) / wall_piece_longest));  // (seen from above)
}

} // namespace

std::vector<WallPiece> wall_pieces_below(const FloorMesh& floor, Vec3 a, Vec3 b, float most) {
    const float whole = wall_height_below(floor, a, b, most);
    const int count = piece_count(a, b);
    if (floor.open_pieces.empty()) {
        if (whole >= most || count <= 1) {
            return {{a, b, whole}};  // nothing over it, or too short to share
        }
    }
    std::vector<WallPiece> pieces;
    bool joins = false;  // the piece before stands (none left out between)
    for (int i = 0; i < std::max(count, 1); ++i) {
        const auto [p, q] = count > 1 ? piece_of(a, b, i, count) : std::pair<Vec3, Vec3>{a, b};
        if (!floor.open_pieces.empty() && floor.open_pieces.contains(piece_key(p, q))) {
            joins = false;  // between Galaxies' floor and the drawn rock's, level
            continue;
        }
        const float height = whole >= most ? whole : wall_height_below(floor, p, q, most);
        if (joins && std::abs(pieces.back().height - height) < 0.01f) {  // (the same, but for rounding)
            pieces.back().b = q;
            pieces.back().height = std::min(pieces.back().height, height);
        } else {
            pieces.push_back({p, q, height});
        }
        joins = true;
    }
    return pieces;
}

namespace {

// (x, z) in triangle t seen from above: its height there.
std::optional<float> height_in(const std::array<Vec3, 3>& t, float x, float z) {
    const Vec3 &u = t[0], &v = t[1], &w = t[2];
    const float d = (v.z - w.z) * (u.x - w.x) + (w.x - v.x) * (u.z - w.z);
    if (std::abs(d) < 1e-9f) return std::nullopt;
    const float l0 = ((v.z - w.z) * (x - w.x) + (w.x - v.x) * (z - w.z)) / d;
    const float l1 = ((w.z - u.z) * (x - w.x) + (u.x - w.x) * (z - w.z)) / d;
    const float l2 = 1.0f - l0 - l1;
    if (l0 < -1e-4f || l1 < -1e-4f || l2 < -1e-4f) return std::nullopt;
    return l0 * u.y + l1 * v.y + l2 * w.y;
}

// Whether the segment from o by d (0..1) meets triangle t, either side.
bool segment_meets(Vec3 o, Vec3 d, const std::array<Vec3, 3>& t) {
    const Vec3 e1 = t[1] - t[0], e2 = t[2] - t[0];
    const Vec3 p = cross(d, e2);
    const float det = dot(e1, p);
    if (std::abs(det) < 1e-12f) return false;
    const float inv = 1.0f / det;
    const Vec3 s = o - t[0];
    const float u = dot(s, p) * inv;
    if (u < 0 || u > 1) return false;
    const Vec3 q = cross(s, e1);
    const float v = dot(d, q) * inv;
    if (v < 0 || u + v > 1) return false;
    const float at = dot(e2, q) * inv;
    return at >= 0 && at <= 1;
}

// The nearest distance from p to a doorway's polygon (a fan of triangles),
// at most as far as its corners are.
float distance_to_polygon(Vec3 p, const std::vector<Vec3>& polygon) {
    float best = 1e30f;
    const auto to_segment = [&](Vec3 a, Vec3 b) {
        const Vec3 ab = b - a;
        const float l2 = dot(ab, ab);
        const float f = l2 > 0 ? std::clamp(dot(p - a, ab) / l2, 0.0f, 1.0f) : 0.0f;
        return length(p - (a + ab * f));
    };
    for (size_t i = 0; i < polygon.size(); ++i) best = std::min(best, to_segment(polygon[i], polygon[(i + 1) % polygon.size()]));
    for (size_t i = 1; i + 1 < polygon.size(); ++i) {
        const Vec3 a = polygon[0], b = polygon[i], c = polygon[i + 1];
        const Vec3 n = cross(b - a, c - a);
        const float l = length(n);
        if (l < 1e-9f) continue;
        const Vec3 u = n * (1.0f / l);
        const float off = dot(p - a, u);
        const Vec3 on = p - u * off;  // p on the triangle's plane: inside it?
        const bool in = dot(cross(b - a, on - a), n) >= 0 && dot(cross(c - b, on - b), n) >= 0 &&
                        dot(cross(a - c, on - c), n) >= 0;
        if (in) best = std::min(best, std::abs(off));
    }
    return best;
}

// Triangles by the 1 m squares (seen from above) their bounds cover.
class SquareIndex {
public:
    void add(uint32_t i, const std::array<Vec3, 3>& t) {
        const auto lo_x = int(std::floor(std::min({t[0].x, t[1].x, t[2].x}))), hi_x = int(std::floor(std::max({t[0].x, t[1].x, t[2].x})));
        const auto lo_z = int(std::floor(std::min({t[0].z, t[1].z, t[2].z}))), hi_z = int(std::floor(std::max({t[0].z, t[1].z, t[2].z})));
        if (int64_t(hi_x - lo_x + 1) * (hi_z - lo_z + 1) > 40000) return;  // (no room's triangle is 200 m across)
        for (int x = lo_x; x <= hi_x; ++x) {
            for (int z = lo_z; z <= hi_z; ++z) squares_[key(x, z)].push_back(i);
        }
    }
    const std::vector<uint32_t>& at(float x, float z) const {
        static const std::vector<uint32_t> none;
        const auto found = squares_.find(key(int(std::floor(x)), int(std::floor(z))));
        return found == squares_.end() ? none : found->second;
    }

private:
    static int64_t key(int x, int z) { return (int64_t(x) << 32) ^ int64_t(uint32_t(z)); }
    std::map<int64_t, std::vector<uint32_t>> squares_;
};

} // namespace

double extend_floor_over_drawn(FloorMesh& floor, const std::vector<DrawnFace>& drawn,
                               const std::vector<std::vector<Vec3>>& openings) {
    const size_t own = std::min(floor.triangles.size(), floor.drawn_from);
    const auto corners = [&](const FloorMesh::Triangle& t) {
        return std::array<Vec3, 3>{floor.vertices[t.corners[0]], floor.vertices[t.corners[1]], floor.vertices[t.corners[2]]};
    };
    SquareIndex floor_index, drawn_index;
    for (size_t i = 0; i < own; ++i) floor_index.add(uint32_t(i), corners(floor.triangles[i]));
    for (size_t i = 0; i < drawn.size(); ++i) drawn_index.add(uint32_t(i), drawn[i].t);
    // Whether Galaxies' floor is at (x, z) within `within` of y.
    const auto on_floor = [&](Vec3 s, float within) {
        for (const uint32_t i : floor_index.at(s.x, s.z)) {
            const auto h = height_in(corners(floor.triangles[i]), s.x, s.z);
            if (h && std::abs(*h - s.y) < within) return true;
        }
        return false;
    };
    // Its middle and its corners a sixth of the way in.
    const auto samples = [](const std::array<Vec3, 3>& t) {
        const Vec3 m = (t[0] + t[1] + t[2]) * (1.0f / 3);
        return std::array<Vec3, 4>{m, t[0] + (m - t[0]) * 0.15f, t[1] + (m - t[1]) * 0.15f, t[2] + (m - t[2]) * 0.15f};
    };
    const float up = std::cos(drawn_floor_slope * 3.14159265f / 180);
    // The rock it may go over: facing up, gentle, not all on the floor
    // already, nothing drawn over it within the headroom, off the doorways.
    std::vector<uint32_t> rock;
    std::vector<int> rock_of(drawn.size(), -1);
    for (size_t i = 0; i < drawn.size(); ++i) {
        const DrawnFace& f = drawn[i];
        if (f.n.y < up) continue;
        const std::array<Vec3, 4> at = samples(f.t);
        if (std::all_of(at.begin(), at.end(), [&](Vec3 s) { return on_floor(s, 0.5f); })) continue;
        bool clear = true;
        for (const Vec3& s : at) {
            const Vec3 from = s + Vec3{0, 0.05f, 0}, way{0, drawn_floor_headroom - 0.05f, 0};
            for (const uint32_t j : drawn_index.at(s.x, s.z)) {
                if (j != i && segment_meets(from, way, drawn[j].t)) {
                    clear = false;
                    break;
                }
            }
            if (!clear) break;
        }
        for (const std::vector<Vec3>& opening : openings) {
            for (const Vec3& v : f.t) clear = clear && distance_to_polygon(v, opening) >= drawn_floor_opening_clear;
        }
        if (!clear) continue;
        rock_of[i] = int(rock.size());
        rock.push_back(uint32_t(i));
    }
    if (rock.empty()) return 0;
    SquareIndex rock_index;
    for (size_t k = 0; k < rock.size(); ++k) rock_index.add(uint32_t(k), drawn[rock[k]].t);
    // The rock at (x, z) within drawn_floor_level of y, the nearest so.
    const auto rock_at = [&](float x, float z, float y) -> int {
        int best = -1;
        float nearest = drawn_floor_level;
        for (const uint32_t k : rock_index.at(x, z)) {
            const auto h = height_in(drawn[rock[k]].t, x, z);
            if (h && std::abs(*h - y) <= nearest) {
                nearest = std::abs(*h - y);
                best = int(k);
            }
        }
        return best;
    };
    // Along edge a-b of a triangle whose third corner is `inner`: points
    // every quarter metre or so (short of its ends), each with the way
    // across it out of the triangle (level, unit).
    const auto along = [](Vec3 a, Vec3 b, Vec3 inner, const auto& visit) {
        Vec3 out{b.z - a.z, 0, -(b.x - a.x)};
        const float l = length(out);
        if (l < 1e-5f) return;
        out = out * (1.0f / l);
        if (dot(out, inner - a) > 0) out = out * -1.0f;
        const int n = std::max(1, int(std::ceil(l / 0.25f)));
        for (int s = 0; s < n; ++s) visit(a + (b - a) * ((float(s) + 0.5f) / float(n)), out);
    };
    // From Galaxies' floor's walls out, then from the rock taken on.
    std::vector<float> base(rock.size(), 0);
    std::vector<bool> taken(rock.size(), false);
    std::vector<uint32_t> queue;
    const auto take = [&](int k, float from_y) {
        if (k < 0 || taken[size_t(k)]) return;
        const std::array<Vec3, 3>& t = drawn[rock[size_t(k)]].t;
        for (const Vec3& v : t) {
            if (std::abs(v.y - from_y) > drawn_floor_rise) return;
        }
        taken[size_t(k)] = true;
        base[size_t(k)] = from_y;
        queue.push_back(uint32_t(k));
    };
    for (size_t i = 0; i < own; ++i) {
        const FloorMesh::Triangle& t = floor.triangles[i];
        for (size_t e = 0; e < 3; ++e) {
            if (t.neighbors[e] >= 0 || t.crossable[e]) continue;
            const Vec3 a = floor.vertices[t.corners[e]], b = floor.vertices[t.corners[(e + 1) % 3]];
            along(a, b, floor.vertices[t.corners[(e + 2) % 3]], [&](Vec3 p, Vec3 out) {
                for (const float reach : {0.05f, drawn_floor_reach}) {
                    take(rock_at(p.x + out.x * reach, p.z + out.z * reach, p.y), p.y);
                }
            });
        }
    }
    for (size_t next = 0; next < queue.size(); ++next) {
        const uint32_t k = queue[next];
        const std::array<Vec3, 3>& t = drawn[rock[k]].t;
        for (size_t e = 0; e < 3; ++e) {
            along(t[e], t[(e + 1) % 3], t[(e + 2) % 3], [&](Vec3 p, Vec3 out) {
                take(rock_at(p.x + out.x * 0.1f, p.z + out.z * 0.1f, p.y), base[k]);
            });
        }
    }
    // Put in as the floor's, welded, linked where two share an edge.
    floor.drawn_from = floor.triangles.size();
    std::map<std::array<int32_t, 3>, uint32_t> welded;
    const auto vertex = [&](Vec3 v) {
        const std::array<int32_t, 3> key{int32_t(std::lround(v.x * 1000)), int32_t(std::lround(v.y * 1000)),
                                         int32_t(std::lround(v.z * 1000))};
        const auto [it, fresh] = welded.try_emplace(key, uint32_t(floor.vertices.size()));
        if (fresh) floor.vertices.push_back(v);
        return it->second;
    };
    double area = 0;
    std::map<std::pair<uint32_t, uint32_t>, std::pair<size_t, size_t>> edges;  // its corners -> triangle, edge
    for (size_t k = 0; k < rock.size(); ++k) {
        if (!taken[k]) continue;
        const std::array<Vec3, 3>& t = drawn[rock[k]].t;
        FloorMesh::Triangle added;
        added.corners = {vertex(t[0]), vertex(t[1]), vertex(t[2])};
        if (added.corners[0] == added.corners[1] || added.corners[1] == added.corners[2] || added.corners[0] == added.corners[2]) continue;
        added.neighbors = {-1, -1, -1};
        added.crossable = {false, false, false};
        added.portal = {-1, -1, -1};
        const size_t index = floor.triangles.size();
        for (size_t e = 0; e < 3; ++e) {
            const uint32_t a = added.corners[e], b = added.corners[(e + 1) % 3];
            const auto other = edges.find({std::min(a, b), std::max(a, b)});
            if (other != edges.end() && other->second.first != size_t(-1)) {
                const auto [j, f] = other->second;
                added.neighbors[e] = int32_t(j);
                added.crossable[e] = true;
                floor.triangles[j].neighbors[f] = int32_t(index);
                floor.triangles[j].crossable[f] = true;
                other->second.first = size_t(-1);  // (two to an edge at most)
            } else if (other == edges.end()) {
                edges[{std::min(a, b), std::max(a, b)}] = {index, e};
            }
        }
        floor.triangles.push_back(added);
        area += 0.5 * length(cross(t[1] - t[0], t[2] - t[0]));
    }
    if (floor.triangles.size() == floor.drawn_from) {
        floor.drawn_from = size_t(-1);
        return 0;
    }
    // The wall pieces with floor level beside them both ways, the rock's on
    // one side at least: left out.
    SquareIndex all_index;
    for (size_t i = 0; i < floor.triangles.size(); ++i) all_index.add(uint32_t(i), corners(floor.triangles[i]));
    // 0: no floor level with y at (x, z); 1: Galaxies'; 2: the rock's.
    const auto level_at = [&](float x, float z, float y) {
        int found = 0;
        for (const uint32_t i : all_index.at(x, z)) {
            const auto h = height_in(corners(floor.triangles[i]), x, z);
            if (h && std::abs(*h - y) <= drawn_floor_level) found = std::max(found, i >= floor.drawn_from ? 2 : 1);
        }
        return found;
    };
    for (const auto& [a, b] : floor_walls(floor)) {
        const int count = piece_count(a, b);
        for (int i = 0; i < std::max(count, 1); ++i) {
            const auto [p, q] = count > 1 ? piece_of(a, b, i, count) : std::pair<Vec3, Vec3>{a, b};
            const Vec3 m = (p + q) * 0.5f;
            Vec3 across{q.z - p.z, 0, -(q.x - p.x)};
            const float l = length(across);
            if (l < 1e-5f) continue;
            across = across * (drawn_floor_reach / l);
            const int one = level_at(m.x + across.x, m.z + across.z, m.y), other = level_at(m.x - across.x, m.z - across.z, m.y);
            if (one > 0 && other > 0 && std::max(one, other) == 2) floor.open_pieces.insert(piece_key(p, q));
        }
    }
    return area;
}

} // namespace swbfo::swg
