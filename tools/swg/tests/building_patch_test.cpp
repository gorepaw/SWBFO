// Checks the building patch's geometry on small synthetic meshes and floors
// (no game data): cutting a volume out of a mesh, opening a floor's wall.

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "swg/building_patch.h"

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

bool near(float a, float b, float tolerance = 1e-3f) {
    return std::abs(a - b) <= tolerance;
}

// Total area of a mesh's triangles, and the sum of their (unnormalized)
// normals' z: which way they face, weighted by area.
float area(const StaticMesh& mesh, float* facing_z = nullptr) {
    float total = 0, z = 0;
    for (const StaticMesh::Part& part : mesh.parts) {
        for (size_t i = 0; i + 2 < part.indices.size(); i += 3) {
            const Vec3 a = part.positions[part.indices[i]], b = part.positions[part.indices[i + 1]],
                       c = part.positions[part.indices[i + 2]];
            const Vec3 n = cross(b - a, c - a);
            total += length(n) / 2;
            z += n.z / 2;
        }
    }
    if (facing_z != nullptr) *facing_z = z;
    return total;
}

// A 4 x 4 m wall in the plane z = 0 from x, y = 0 to 4, facing +z, its
// texture coordinates its x and y over 4.
StaticMesh wall() {
    StaticMesh mesh;
    StaticMesh::Part part{.shader = "shader/wall.sht"};
    part.positions = {{0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0}};
    part.normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
    part.uv = {{{0, 0}}, {{1, 0}}, {{1, 1}}, {{0, 1}}};
    part.indices = {0, 1, 2, 0, 2, 3};
    mesh.parts.push_back(part);
    return mesh;
}

void test_prism() {
    // A unit square either way round gives the same outward planes.
    for (const bool reversed : {false, true}) {
        std::vector<std::array<float, 2>> square{{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        if (reversed) std::reverse(square.begin(), square.end());
        const ConvexVolume volume = ConvexVolume::prism(square, 0, 2);
        CHECK(volume.planes.size() == 6);
        const auto inside = [&](Vec3 p) {
            for (const auto& plane : volume.planes) {
                if (dot(plane.normal, p) > plane.offset) return false;
            }
            return true;
        };
        CHECK(inside({0.5f, 1, 0.5f}));
        CHECK(!inside({1.5f, 1, 0.5f}));
        CHECK(!inside({0.5f, 1, -0.5f}));
        CHECK(!inside({0.5f, 2.5f, 0.5f}));
    }
}

void test_cut_volume() {
    // A doorway 2 m wide, 3 m tall, through the middle of the wall's foot.
    StaticMesh mesh = wall();
    StaticMesh removed;
    cut_volume(mesh, ConvexVolume::prism({{1, -0.5f}, {3, -0.5f}, {3, 0.5f}, {1, 0.5f}}, 0, 3), &removed);
    float kept_facing = 0, removed_facing = 0;
    CHECK(near(area(mesh, &kept_facing), 16 - 6));
    CHECK(near(area(removed, &removed_facing), 6));
    // Every piece still faces the way the wall did.
    CHECK(near(kept_facing, 10));
    CHECK(near(removed_facing, 6));
    CHECK(removed.parts.size() == 1 && removed.parts[0].shader == "shader/wall.sht");
    // Texture coordinates and normals follow the cut: at x = 1, u = 0.25.
    bool found_cut_corner = false;
    for (size_t i = 0; i < removed.parts[0].positions.size(); ++i) {
        const Vec3 p = removed.parts[0].positions[i];
        if (near(p.x, 1) && near(p.y, 3)) {
            found_cut_corner = true;
            CHECK(near(removed.parts[0].uv[i][0], 0.25f));
            CHECK(near(removed.parts[0].uv[i][1], 0.75f));
            CHECK(near(removed.parts[0].normals[i].z, 1));
        }
    }
    CHECK(found_cut_corner);

    // A volume the wall only touches (its face on a plane) cuts nothing.
    StaticMesh touching = wall();
    StaticMesh none;
    cut_volume(touching, ConvexVolume::prism({{1, 0}, {3, 0}, {3, 1}, {1, 1}}, 0, 3), &none);
    CHECK(near(area(touching), 16));
    CHECK(none.parts.empty());

    // One that misses it leaves its triangles as they were.
    StaticMesh missed = wall();
    cut_volume(missed, ConvexVolume::prism({{10, -1}, {11, -1}, {11, 1}, {10, 1}}, 0, 3));
    CHECK(missed.parts[0].indices == (std::vector<uint32_t>{0, 1, 2, 0, 2, 3}));
    CHECK(missed.parts[0].positions.size() == 4);
}

// A 4 x 4 m floor at y = 0 of two triangles, all its outer edges walls.
FloorMesh floor_square() {
    FloorMesh floor;
    floor.vertices = {{0, 0, 0}, {4, 0, 0}, {4, 0, 4}, {0, 0, 4}};
    FloorMesh::Triangle a, b;
    a.corners = {0, 1, 2};
    a.neighbors = {-1, -1, 1};
    a.crossable = {false, false, true};
    a.portal = {-1, -1, -1};
    b.corners = {0, 2, 3};
    b.neighbors = {0, -1, -1};
    b.crossable = {true, false, false};
    b.portal = {-1, -1, -1};
    floor.triangles = {a, b};
    return floor;
}

float wall_length(const FloorMesh& floor) {
    float total = 0;
    for (const auto& [a, b] : floor_walls(floor)) total += length(b - a);
    return total;
}

void test_open_floor_edge() {
    // A whole edge.
    FloorMesh whole = floor_square();
    CHECK(near(open_floor_edge(whole, {0, 0, 0}, {4, 0, 0}), 4));
    CHECK(near(wall_length(whole), 12));
    CHECK(whole.triangles.size() == 2);

    // Part of one, from either end: split, walls either side of the opening.
    FloorMesh part = floor_square();
    CHECK(near(open_floor_edge(part, {3, 0, 0}, {1, 0, 0}), 2));
    CHECK(near(wall_length(part), 14));
    CHECK(part.triangles.size() == 4);
    for (const auto& [a, b] : floor_walls(part)) {
        // No wall is left on the opening (z = 0, between x 1 and 3).
        if (near(a.z, 0) && near(b.z, 0)) {
            CHECK(std::max(a.x, b.x) <= 1.001f || std::min(a.x, b.x) >= 2.999f);
        }
    }

    // One reaching past the edge opens what it covers.
    FloorMesh past = floor_square();
    CHECK(near(open_floor_edge(past, {2, 0, 4}, {-3, 0, 4}), 2));
    CHECK(near(wall_length(past), 14));

    // A segment off the floor's edges opens nothing.
    FloorMesh off = floor_square();
    CHECK(near(open_floor_edge(off, {0, 0, 1}, {4, 0, 1}), 0));
    CHECK(near(wall_length(off), 16));
}

} // namespace

int main() {
    test_prism();
    test_cut_volume();
    test_open_floor_edge();
    if (failures == 0) {
        std::printf("building_patch_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
