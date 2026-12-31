// Builds a small synthetic building and floor (no game data) and checks parsing.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "swg/portal_layout.h"

using namespace swbfo;
using namespace swbfo::swg;

namespace {

int failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                \
        }                                                              \
    } while (0)

using Bytes = std::vector<uint8_t>;

Bytes chunk(const char* tag, const Bytes& payload) {
    Bytes out(tag, tag + 4);
    const auto size = static_cast<uint32_t>(payload.size());
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<uint8_t>(size >> shift));
    }
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

Bytes form(const char* name, const std::vector<Bytes>& children) {
    Bytes payload(name, name + 4);
    for (const Bytes& child : children) {
        payload.insert(payload.end(), child.begin(), child.end());
    }
    return chunk("FORM", payload);
}

template <class T>
void put(Bytes& out, T value) {
    uint8_t raw[sizeof(T)];
    std::memcpy(raw, &value, sizeof(T));
    out.insert(out.end(), raw, raw + sizeof(T));
}

void put_string(Bytes& out, const std::string& s) {
    out.insert(out.end(), s.begin(), s.end());
    out.push_back(0);
}

void put_transform(Bytes& out, Vec3 t) {
    const float rows[3][4] = {{1, 0, 0, t.x}, {0, 1, 0, t.y}, {0, 0, 1, t.z}};
    for (const auto& row : rows) {
        for (const float v : row) {
            put(out, v);
        }
    }
}

// A cell portal (PRTL 0004).
Bytes cell_portal(int32_t portal, int32_t target, const std::string& door) {
    Bytes data;
    put<uint8_t>(data, 1);  // passable
    put(data, portal);
    put<uint8_t>(data, 0);  // clockwise
    put(data, target);
    put_string(data, door);
    put<uint8_t>(data, door.empty() ? 0 : 1);
    put_transform(data, {1, 0, 2});
    return form("PRTL", {chunk("0004", data)});
}

Bytes cell(const std::string& name, const std::string& floor, const std::vector<Bytes>& portals, const Bytes& lights) {
    Bytes data;
    put(data, int32_t(portals.size()));
    put<uint8_t>(data, 1);  // can see parent
    put_string(data, name);
    put_string(data, "appearance/mesh/" + name + ".msh");
    put<uint8_t>(data, floor.empty() ? 0 : 1);
    if (!floor.empty()) {
        put_string(data, floor);
    }
    std::vector<Bytes> children{chunk("DATA", data), form("NULL", {})};
    children.insert(children.end(), portals.begin(), portals.end());
    if (!lights.empty()) {
        children.push_back(chunk("LGHT", lights));
    }
    return form("CELL", {form("0005", children)});
}

Bytes two_cell_building() {
    Bytes counts, quad;
    put<int32_t>(counts, 1);  // portals
    put<int32_t>(counts, 2);  // cells
    put<int32_t>(quad, 4);
    for (const Vec3 v : {Vec3{0, 0, 0}, Vec3{0, 3, 0}, Vec3{2, 3, 0}, Vec3{2, 0, 0}}) {
        put(quad, v.x);
        put(quad, v.y);
        put(quad, v.z);
    }
    Bytes lights;
    put<int32_t>(lights, 1);
    put<uint8_t>(lights, 2);  // point
    for (const float v : {1.0f, 0.5f, 0.25f, 0.125f, 1.0f, 0.0f, 0.0f, 0.0f}) {
        put(lights, v);  // diffuse, specular (argb)
    }
    put_transform(lights, {4, 2, 6});
    for (const float v : {0.0f, 1.0f, 0.0f}) {
        put(lights, v);
    }
    // The exterior has no floor and ends right after its "no floor" flag.
    return form("PRTO", {form("0003", {chunk("DATA", counts), form("PRTS", {chunk("PRTL", quad)}),
                                       form("CELS", {cell("r0", "", {cell_portal(0, 1, "door")}, {}),
                                                     cell("room", "floor.flr", {cell_portal(0, 0, "")}, lights)})})});
}

void test_portal_layout() {
    const PortalLayout layout = parse_portal_layout(two_cell_building());
    CHECK(layout.portals.size() == 1 && layout.portals[0].size() == 4);
    CHECK(layout.portals[0][2].x == 2 && layout.portals[0][2].y == 3);
    CHECK(layout.cells.size() == 2);
    CHECK(layout.cells[0].name == "r0" && layout.cells[0].floor.empty());
    CHECK(layout.cells[1].name == "room" && layout.cells[1].floor == "floor.flr");
    CHECK(layout.cells[1].appearance == "appearance/mesh/room.msh");
    CHECK(layout.cells[0].portals.size() == 1 && layout.cells[0].portals[0].target_cell == 1);
    CHECK(layout.cells[0].portals[0].door_style == "door" && layout.cells[0].portals[0].has_door_hardpoint);
    CHECK(layout.cells[0].portals[0].door_transform.at(2, 3) == 2);
    CHECK(layout.cells[1].lights.size() == 1);
    const PortalLayout::Light& light = layout.cells[1].lights[0];
    CHECK(light.kind == PortalLayout::Light::Kind::point);
    CHECK(light.diffuse[1] == 0.5f && light.transform.at(1, 3) == 2 && light.attenuation[1] == 1);
}

// Two triangles sharing an edge; one boundary edge is a doorway. `old`: a
// version 0005 floor (no counts), its doorway marked by its portal id alone.
Bytes two_triangle_floor(bool old = false) {
    Bytes vert, tris;
    if (!old) put<int32_t>(vert, 4);
    for (const Vec3 v : {Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{1, 0, 1}, Vec3{0, 0, 1}}) {
        put(vert, v.x);
        put(vert, v.y);
        put(vert, v.z);
    }
    if (!old) put<int32_t>(tris, 2);
    auto triangle = [&](std::array<int32_t, 3> corners, int32_t index, std::array<int32_t, 3> neighbors,
                        std::array<uint8_t, 3> crossable, std::array<int32_t, 3> portals) {
        for (const int32_t c : corners) {
            put(tris, c);
        }
        put(tris, index);
        for (const int32_t n : neighbors) {
            put(tris, n);
        }
        for (const float n : {0.0f, -1.0f, 0.0f}) {
            put(tris, n);
        }
        for (const uint8_t c : crossable) {
            put(tris, c);
        }
        put<uint8_t>(tris, 0);
        put<int32_t>(tris, 0);
        for (const int32_t p : portals) {
            put(tris, p);
        }
    };
    // Triangle 0: 0-1-2; edge 0-1 is a doorway (portal 0), edge 1-2 a wall, edge 2-0 shared.
    triangle({0, 1, 2}, 0, {-1, -1, 1}, {uint8_t(old ? 0 : 1), 0, 1}, {0, -1, -1});
    // Triangle 1: 0-2-3; edges 2-3 and 3-0 are walls.
    triangle({0, 2, 3}, 1, {0, -1, -1}, {1, 0, 0}, {-1, -1, -1});
    return form("FLOR", {form(old ? "0005" : "0006", {chunk("VERT", vert), chunk("TRIS", tris)})});
}

void test_floor() {
    const FloorMesh floor = parse_floor(two_triangle_floor());
    CHECK(floor.vertices.size() == 4 && floor.triangles.size() == 2);
    CHECK(floor.triangles[1].corners[2] == 3);
    CHECK(floor.triangles[0].neighbors[2] == 1 && floor.triangles[0].portal[0] == 0);
    CHECK(floor.triangles[0].crossable[0] && !floor.triangles[0].crossable[1]);

    const auto walls = floor_walls(floor);
    CHECK(walls.size() == 3);  // the doorway and the shared edge stay open
    for (const auto& wall : walls) {
        const bool doorway = (wall[0].x == 0 && wall[0].z == 0 && wall[1].x == 1 && wall[1].z == 0);
        CHECK(!doorway);
    }

    // Before 0006 a doorway is marked by its portal id alone: still open.
    const FloorMesh old = parse_floor(two_triangle_floor(true));
    CHECK(old.triangles.size() == 2 && old.triangles[0].crossable[0] && !old.triangles[0].crossable[1]);
    CHECK(floor_walls(old).size() == 3);
}

// A wall rises 3 m from its edge, unless the floor runs over it: then to
// just under that (the Death Watch Bunker's storage room, whose ramp passes
// over the room's floor's edge, and a 3 m wall poked through the ramp).
void test_wall_under_a_ramp() {
    FloorMesh floor;
    // The room's floor at y 0, x 0-4, z 0-4; its edge at z 4 is a wall.
    floor.vertices = {{0, 0, 0}, {4, 0, 0}, {4, 0, 4}, {0, 0, 4},
                      // A ramp over that edge: from y 1 at z 0 up to y 3 at z 8.
                      {0, 1, 0}, {4, 1, 0}, {4, 3, 8}, {0, 3, 8}};
    floor.triangles = {{{0, 1, 2}, {-1, -1, 1}, {false, false, true}, {-1, -1, -1}},
                       {{0, 2, 3}, {0, -1, -1}, {true, false, false}, {-1, -1, -1}},
                       {{4, 5, 6}, {-1, -1, 3}, {true, true, true}, {-1, -1, -1}},
                       {{4, 6, 7}, {2, -1, -1}, {true, true, true}, {-1, -1, -1}}};
    // The ramp over z 4 is at y 2: the wall stops just under it.
    const float under_ramp = wall_height_below(floor, {4, 0, 4}, {0, 0, 4}, 3.0f);
    CHECK(under_ramp > 1.8f && under_ramp < 2.0f);
    // The edge at x 4 runs under the ramp from y 1 to y 2: the lowest bounds it.
    const float side = wall_height_below(floor, {4, 0, 0}, {4, 0, 4}, 3.0f);
    CHECK(side > 1.0f && side < 1.3f);
    // A ramp whose side stops 0.1 m short of that edge (as the Death Watch
    // Bunker's storeroom's does) still bounds it.
    FloorMesh narrow = floor;
    narrow.vertices[5].x = narrow.vertices[6].x = 3.9f;
    const float beside = wall_height_below(narrow, {4, 0, 0}, {4, 0, 4}, 3.0f);
    CHECK(beside > 1.0f && beside < 1.3f);
    // Nothing over an edge out past the ramp: the full 3 m.
    FloorMesh room = floor;
    room.triangles.resize(2);
    CHECK(wall_height_below(room, {4, 0, 4}, {0, 0, 4}, 3.0f) == 3.0f);
}

// A wall is lowered only where the floor runs over it (admin report 372: the
// top of the stairs up to Jabba's dais ran half under the ledge in front of
// his throne and half along a gap in the floor; lowered to 0.31 m along all
// of it, the wall was stepped over and the player fell through the floor).
void test_wall_pieces() {
    FloorMesh floor;
    // The room's floor at y 0, x 0-4, z 0-4; its edge at z 4 is a wall.
    floor.vertices = {{0, 0, 0}, {4, 0, 0}, {4, 0, 4}, {0, 0, 4},
                      // A ledge 0.6 m up over that edge's half from x 0 to 2.
                      {0, 0.6f, 3.8f}, {2, 0.6f, 3.8f}, {2, 0.6f, 6}, {0, 0.6f, 6}};
    floor.triangles = {{{0, 1, 2}, {-1, -1, 1}, {false, false, true}, {-1, -1, -1}},
                       {{0, 2, 3}, {0, -1, -1}, {true, false, false}, {-1, -1, -1}},
                       {{4, 5, 6}, {-1, -1, 3}, {false, false, true}, {-1, -1, -1}},
                       {{4, 6, 7}, {2, -1, -1}, {true, false, false}, {-1, -1, -1}}};
    // As one, the whole edge's wall stops under the ledge...
    const Vec3 a{4, 0, 4}, b{0, 0, 4};
    const float whole = wall_height_below(floor, a, b, 3.0f);
    CHECK(whole > 0.5f && whole < 0.6f);
    // ...but in pieces, only the half under it: the other half stands 3 m.
    const std::vector<WallPiece> pieces = wall_pieces_below(floor, a, b, 3.0f);
    CHECK(pieces.size() == 2);
    if (pieces.size() == 2) {
        CHECK(pieces[0].a.x == 4 && pieces[0].height == 3.0f);
        CHECK(std::abs(pieces[0].b.x - 2) < 1e-4f && pieces[1].a.x == pieces[0].b.x);
        CHECK(pieces[1].b.x == 0 && std::abs(pieces[1].height - whole) < 0.01f);
    }
    // Nothing over it: one piece, the whole edge, 3 m.
    FloorMesh room = floor;
    room.triangles.resize(2);
    const std::vector<WallPiece> open = wall_pieces_below(room, a, b, 3.0f);
    CHECK(open.size() == 1 && open[0].a.x == 4 && open[0].b.x == 0 && open[0].height == 3.0f);
    // Over all of it (the ledge the room's width): one piece, as low as before.
    FloorMesh covered = floor;
    covered.vertices[5].x = covered.vertices[6].x = 4;
    const std::vector<WallPiece> under = wall_pieces_below(covered, a, b, 3.0f);
    CHECK(under.size() == 1 && std::abs(under[0].height - wall_height_below(covered, a, b, 3.0f)) < 0.01f);
}

// Admin report 379: a cave room's floor stops short of its drawn rock, and
// where the rock carries on level with it (a ledge at a bend) the floor's
// edge wall stood in the open. The floor is carried over such rock, with
// walls where the rock stops, and only such rock.
FloorMesh square_room() {
    FloorMesh floor;
    // y 0, x 0-4, z 0-4; every outer edge a wall.
    floor.vertices = {{0, 0, 0}, {4, 0, 0}, {4, 0, 4}, {0, 0, 4}};
    floor.triangles = {{{0, 1, 2}, {-1, -1, 1}, {false, false, true}, {-1, -1, -1}},
                       {{0, 2, 3}, {0, -1, -1}, {true, false, false}, {-1, -1, -1}}};
    return floor;
}

// A level quad of drawn rock (two faces) facing `up` (+1 up, -1 down).
void add_quad(std::vector<DrawnFace>& out, Vec3 a, Vec3 b, Vec3 c, Vec3 d, float up = 1) {
    for (const std::array<Vec3, 3>& t : {std::array<Vec3, 3>{a, b, c}, std::array<Vec3, 3>{a, c, d}}) {
        Vec3 n = normalized(cross(t[1] - t[0], t[2] - t[0]));
        if (n.y * up < 0) n = n * -1.0f;
        out.push_back({t, n});
    }
}

// The wall along the room's z = 4 edge, as pieces: how long they are in all
// and where they start and stop (x).
struct Run {
    float length = 0, lo = 1e9f, hi = -1e9f, lowest = 1e9f;
};
Run edge_walls(const FloorMesh& floor, float z) {
    Run run;
    for (const auto& [a, b] : floor_walls(floor)) {
        if (std::abs(a.z - z) > 1e-4f || std::abs(b.z - z) > 1e-4f) continue;
        for (const WallPiece& piece : wall_pieces_below(floor, a, b, 3.0f)) {
            run.length += std::abs(piece.b.x - piece.a.x);
            run.lo = std::min({run.lo, piece.a.x, piece.b.x});
            run.hi = std::max({run.hi, piece.a.x, piece.b.x});
            run.lowest = std::min(run.lowest, piece.height);
        }
    }
    return run;
}

void test_floor_over_drawn_rock() {
    // A ledge of rock 2 m deep past the z = 4 wall, over its half from x 0 to
    // 2, 5 cm over the floor, and the rock rising sheer behind it at z = 6.
    std::vector<DrawnFace> ledge;
    add_quad(ledge, {0, 0.05f, 4}, {0, 0.05f, 6}, {2, 0.05f, 6}, {2, 0.05f, 4});
    for (const std::array<Vec3, 3>& t : {std::array<Vec3, 3>{Vec3{0, 0.05f, 6}, Vec3{2, 0.05f, 6}, Vec3{2, 3, 6}},
                                         std::array<Vec3, 3>{Vec3{0, 0.05f, 6}, Vec3{2, 3, 6}, Vec3{0, 3, 6}}}) {
        ledge.push_back({t, {0, 0, -1}});
    }
    FloorMesh floor = square_room();
    const double area = extend_floor_over_drawn(floor, ledge, {});
    CHECK(std::abs(area - 4) < 1e-3);
    CHECK(floor.drawn_from == 2 && floor.triangles.size() == 4);  // the ledge's two faces, linked
    if (floor.triangles.size() == 4) CHECK(floor.triangles[2].crossable[2] || floor.triangles[2].crossable[0]);
    // The room's z = 4 wall stands only where no ledge goes on from it (x 2-4), 3 m.
    const Run room = edge_walls(floor, 4);
    CHECK(std::abs(room.length - 2) < 0.01f && room.lo > 1.99f && room.hi < 4.01f && room.lowest == 3.0f);
    // The ledge's own edges stand walls: at the rock (z = 6), and at its
    // sides (x 0, and x 2 over the drop beside it), meeting the room's.
    const Run back = edge_walls(floor, 6);
    CHECK(std::abs(back.length - 2) < 0.01f && back.lowest == 3.0f);
    float side = 0;
    bool meets = false;
    for (const auto& [a, b] : floor_walls(floor)) {
        if (std::abs(a.x - 2) > 1e-4f || std::abs(b.x - 2) > 1e-4f) continue;
        for (const WallPiece& piece : wall_pieces_below(floor, a, b, 3.0f)) {
            side += std::abs(piece.b.z - piece.a.z);
            meets = meets || std::min(piece.a.z, piece.b.z) < 4.01f;
        }
    }
    CHECK(std::abs(side - 2) < 0.01f && meets);
    // Its walls and floor go out with the floor's collision (both kinds of
    // wall_pieces_below's caller read the same pieces).
    CHECK(floor.open_pieces.size() == 8 * 2);  // the room's 8 pieces along x 0-2 and the ledge's 8 back to them

    // Not over: rock with a roof 1 m over it (no headroom), rock 0.8 m up
    // (not level), rock steeper than a body walks (60 degrees), rock facing
    // down (a roof's), rock by a doorway.
    const auto unchanged = [](const std::vector<DrawnFace>& drawn, const std::vector<std::vector<Vec3>>& openings) {
        FloorMesh room = square_room();
        const double added = extend_floor_over_drawn(room, drawn, openings);
        const Run walls = edge_walls(room, 4);
        return added == 0 && room.triangles.size() == 2 && room.drawn_from == size_t(-1) && room.open_pieces.empty() &&
               std::abs(walls.length - 4) < 0.01f;
    };
    std::vector<DrawnFace> low = ledge;
    add_quad(low, {0, 1, 4}, {0, 1, 6}, {2, 1, 6}, {2, 1, 4}, -1);
    CHECK(unchanged(low, {}));
    std::vector<DrawnFace> up;
    add_quad(up, {0, 0.8f, 4}, {0, 0.8f, 6}, {2, 0.8f, 6}, {2, 0.8f, 4});
    CHECK(unchanged(up, {}));
    std::vector<DrawnFace> steep;
    add_quad(steep, {0, 0, 4}, {0, 3.46f, 6}, {2, 3.46f, 6}, {2, 0, 4});
    CHECK(unchanged(steep, {}));
    std::vector<DrawnFace> roof;
    add_quad(roof, {0, 0.05f, 4}, {0, 0.05f, 6}, {2, 0.05f, 6}, {2, 0.05f, 4}, -1);
    CHECK(unchanged(roof, {}));
    CHECK(unchanged(ledge, {{{2.3f, 0, 4.2f}, {2.3f, 0, 6}, {2.3f, 2.5f, 6}, {2.3f, 2.5f, 4.2f}}}));

    // A slope a body walks up (30 degrees, and 50, under Movement's 55) from
    // the edge: taken no more than 1.5 m up from where it starts, and walled
    // where it's cut off.
    for (const float degrees : {30.0f, 50.0f}) {
        std::vector<DrawnFace> slope;
        const float rise = std::tan(degrees * 3.14159265f / 180);
        for (int k = 0; k < 8; ++k) {
            const float z0 = 4 + 0.5f * float(k), z1 = z0 + 0.5f;
            add_quad(slope, {0, (z0 - 4) * rise, z0}, {0, (z1 - 4) * rise, z1}, {4, (z1 - 4) * rise, z1}, {4, (z0 - 4) * rise, z0});
        }
        FloorMesh climb = square_room();
        extend_floor_over_drawn(climb, slope, {});
        float top = 0;
        for (size_t i = climb.drawn_from; i < climb.triangles.size(); ++i) {
            for (const uint32_t c : climb.triangles[i].corners) top = std::max(top, climb.vertices[c].y);
        }
        CHECK(top > 1.0f && top <= 1.5f);
        CHECK(edge_walls(climb, 4).length < 0.01f);  // all open onto the slope
        const float cut = 4 + top / rise;
        CHECK(std::abs(edge_walls(climb, cut).length - 4) < 0.01f);  // and walled where it stops
    }
}

void test_rejects_bad_references() {
    Bytes bytes = two_cell_building();
    // Point r0's portal at cell 7 (the target field follows passable, portal, clockwise).
    const std::string door = "door";
    const auto it = std::search(bytes.begin(), bytes.end(), door.begin(), door.end());
    CHECK(it != bytes.end());
    *(it - 4) = 7;
    bool threw = false;
    try {
        parse_portal_layout(bytes);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

} // namespace

// A door in a doorway with no hardpoint (doorway_door_transform): where the
// dungeon corvette's hardpoints put theirs. Its doorway from cell 1 to 2 (at
// x -39, 0.2 to 2.9 m up) has its door at (-39, 0, 0), +z -x and +x +z; its
// doorway at z -2 has +z +z and +x +x, whichever way either is wound.
void test_doorway_door() {
    const auto near = [](float a, float b) { return std::abs(a - b) < 1e-4f; };
    for (const bool reversed : {false, true}) {
        std::vector<Vec3> across_x{{-39, 0.2f, -1}, {-39, 0.2f, 1}, {-39, 2.9f, 1}, {-39, 2.9f, -1}};
        std::vector<Vec3> across_z{{-11, 0.2f, -2}, {-9, 0.2f, -2}, {-9, 2.9f, -2}, {-11, 2.9f, -2}};
        if (reversed) {
            std::reverse(across_x.begin(), across_x.end());
            std::reverse(across_z.begin(), across_z.end());
        }
        const Mat4 a = doorway_door_transform(across_x);
        CHECK(near(a.at(0, 3), -39) && near(a.at(1, 3), 0) && near(a.at(2, 3), 0));
        CHECK(near(a.at(0, 2), -1) && near(a.at(1, 2), 0) && near(a.at(2, 2), 0));  // z
        CHECK(near(a.at(0, 1), 0) && near(a.at(1, 1), 1) && near(a.at(2, 1), 0));   // y
        CHECK(near(a.at(0, 0), 0) && near(a.at(1, 0), 0) && near(a.at(2, 0), 1));   // x
        const Mat4 b = doorway_door_transform(across_z);
        CHECK(near(b.at(0, 3), -10) && near(b.at(1, 3), 0) && near(b.at(2, 3), -2));
        CHECK(near(b.at(0, 2), 0) && near(b.at(2, 2), 1));
        CHECK(near(b.at(0, 0), 1) && near(b.at(2, 0), 0));
    }
}

int main() {
    test_portal_layout();
    test_floor();
    test_wall_under_a_ramp();
    test_wall_pieces();
    test_floor_over_drawn_rock();
    test_rejects_bad_references();
    test_doorway_door();

    if (failures == 0) {
        std::printf("portal_layout_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
