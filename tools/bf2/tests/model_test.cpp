// Reads a small synthetic munged model, skeleton and textures (no game data),
// and writes the model as glTF.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "bf2/hash.h"
#include "bf2/model.h"
#include "bf2/model_export.h"
#include "bf2/ucfb.h"

using namespace swbfo::bf2;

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

template <typename T>
void put(Bytes& out, T value) {
    uint8_t raw[sizeof(T)];
    std::memcpy(raw, &value, sizeof(T));
    out.insert(out.end(), raw, raw + sizeof(T));
}

Bytes text(const std::string& s) {
    Bytes out(s.begin(), s.end());
    out.push_back(0);
    return out;
}

Bytes chunk(const char* tag, const Bytes& payload) {
    Bytes out(tag, tag + 4);
    put(out, uint32_t(payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
    while (out.size() % 4 != 0) {
        out.push_back(0);
    }
    return out;
}

Bytes join(std::initializer_list<Bytes> parts) {
    Bytes out;
    for (const Bytes& part : parts) {
        out.insert(out.end(), part.begin(), part.end());
    }
    return out;
}

Bytes words(std::initializer_list<uint32_t> values) {
    Bytes out;
    for (const uint32_t v : values) {
        put(out, v);
    }
    return out;
}

// A quad as a 4-index strip: (0,1,2) then (2,1,3). Vertices: position,
// normal (+Y), static lighting (D3D color), texcoords; preceded by a
// compressed copy that must be ignored.
// Upright: the quad stands in the x-y plane instead (a wall, facing +z).
// Its diffuse texture is `texture`, and it hangs from `bone`.
Bytes segment_chunk(const char* texture = "Leaf", const char* bone = "child", bool upright = false) {
    Bytes vertices = words({4, 36, 0x322});  // count, stride, position | normal | static lighting | texcoords
    const float corners[4][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
    for (const auto& c : corners) {
        const std::initializer_list<float> flat{c[0] + 2, 0.5f, c[1], 0.0f, 1.0f, 0.0f};
        const std::initializer_list<float> wall{c[0] + 2, c[1], 0.5f, 0.0f, 0.0f, 1.0f};
        for (const float v : upright ? wall : flat) {
            put(vertices, v);
        }
        for (const uint8_t b : {uint8_t(10), uint8_t(20), uint8_t(30), uint8_t(0)}) {  // B, G, R, A
            vertices.push_back(b);
        }
        put(vertices, c[0]);
        put(vertices, c[1]);
    }
    Bytes indices = words({4});
    for (const uint16_t i : {uint16_t(0), uint16_t(1), uint16_t(2), uint16_t(3)}) {
        put(indices, i);
    }
    Bytes material = words({0x10002});                              // hardedged | doublesided
    for (const uint8_t b : {uint8_t(255), uint8_t(128), uint8_t(64), uint8_t(255)}) {  // diffuse B, G, R, A
        material.push_back(b);
    }
    material.insert(material.end(), 16, 0);
    material.push_back(0);
    Bytes tnam = words({0});
    const Bytes leaf = text(texture);
    tnam.insert(tnam.end(), leaf.begin(), leaf.end());
    const Bytes segment = join({chunk("INFO", words({5, 4, 2})), chunk("MTRL", material), chunk("RTYP", text("Normal")),
                                chunk("TNAM", tnam), chunk("IBUF", indices),
                                chunk("VBUF", join({words({4, 16, 0x1000 | 0x22}), Bytes(64, 0)})),
                                chunk("VBUF", vertices), chunk("BNAM", text(bone))});
    return chunk("segm", segment);
}

Bytes model(const char* name = "test_prop", bool upright = false) {
    return chunk("modl", join({chunk("NAME", text(name)), segment_chunk("Leaf", "child", upright)}));
}

// root at the origin; child at (2, 2, 3) turned 90 degrees about y (its x
// axis is the root's z: the stored columns); tip at (1, 0, 0) from child.
Bytes skeleton() {
    Bytes transforms;
    for (const float v : {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,  //
                          0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 2.0f, 2.0f, 3.0f,  //
                          1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f}) {
        put(transforms, v);
    }
    return chunk("skel", join({chunk("INFO", join({text("test_prop"), words({3})})),
                               chunk("NAME", join({text("root"), text("child"), text("tip")})),
                               chunk("PRNT", join({text(""), text("root"), text("child")})),
                               chunk("XFRM", transforms)}));
}

// A 2x2 texture stored as a bump map (unsupported), DXT1 and A8R8G8B8: the
// last is preferred.
Bytes texture() {
    const auto format = [](uint32_t d3d, const Bytes& body) {
        Bytes info = words({d3d});
        put(info, uint16_t(2));
        put(info, uint16_t(2));
        put(info, uint16_t(1));
        put(info, uint16_t(1));
        put(info, uint32_t(1));
        return chunk("FMT_", join({chunk("INFO", info),
                                   chunk("FACE", chunk("LVL_", join({chunk("INFO", words({0, uint32_t(body.size())})),
                                                                     chunk("BODY", body)})))}));
    };
    Bytes argb;
    for (int i = 0; i < 4; ++i) {
        for (const uint8_t b : {uint8_t(1), uint8_t(2), uint8_t(3), uint8_t(i * 80)}) {  // B, G, R, A
            argb.push_back(b);
        }
    }
    const uint32_t dxt1 = 0x31545844;
    return chunk("tex_", join({chunk("NAME", text("leaf")), chunk("INFO", words({3, 60, dxt1, 21})),
                               format(60, Bytes(8, 0)), format(dxt1, Bytes(8, 0)), format(21, argb)}));
}

// A collision mesh of a quad and a triangle (leaves of 4 and 3 indices) on
// bone "root", and three primitives: a box on "child", a soldier-and-ordnance
// cylinder, and a vehicles-only box (left out of model_collision).
Bytes collision() {
    Bytes positions;
    for (const float v : {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 2.0f, 0.0f}) {
        put(positions, v);
    }
    const auto leaf = [](std::initializer_list<uint16_t> indices) {
        Bytes out{uint8_t(indices.size()), 0, 0, 0, 255, 255, 255};
        for (const uint16_t i : indices) {
            put(out, i);
        }
        return chunk("LEAF", out);
    };
    const Bytes coll = chunk(
        "coll", join({chunk("NAME", text("test_prop")), chunk("NODE", text("root")), chunk("INFO", words({5, 1, 2, 7})),
                      chunk("POSI", positions),
                      chunk("TREE", join({chunk("NODE", Bytes(6, 0)), leaf({0, 1, 2, 3}), leaf({3, 2, 4})}))}));
    const auto primitive = [](const char* name, const char* parent, uint32_t shape, float x, float y, float z) {
        Bytes transform;
        for (const float v : {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f}) {
            put(transform, v);
        }
        Bytes data = words({shape});
        put(data, x);
        put(data, y);
        put(data, z);
        return join({chunk("NAME", text(name)), chunk("PRNT", text(parent)), chunk("XFRM", transform),
                     chunk("DATA", data)});
    };
    const Bytes prim = chunk("prim", join({chunk("INFO", join({text("test_prop"), words({3})})),
                                           primitive("p_crate", "child", 4, 0.5f, 0.5f, 0.5f),
                                           primitive("p_-so-trunk", "root", 2, 0.3f, 4, 0),
                                           primitive("p_-v-wall", "root", 4, 1, 1, 1)}));
    // A prop with primitives only: a crate stopping everything, and a ramp
    // for vehicles (flags without the leading dash).
    const Bytes crate = chunk("prim", join({chunk("INFO", join({text("test_crate"), words({2})})),
                                            primitive("p_crate", "root", 4, 0.5f, 0.5f, 0.5f),
                                            primitive("p_v-ramp", "root", 4, 2, 1, 2)}));
    // A ball (a sphere: shape 0, one radius) and a stray shape 3 with no size.
    const Bytes ball = chunk("prim", join({chunk("INFO", join({text("test_ball"), words({2})})),
                                           primitive("p_ball", "root", 0, 2, 0, 0),
                                           primitive("p_stray", "root", 3, 0, 0, 0)}));
    return join({coll, prim, crate, ball});
}

void test_collision() {
    const Bytes file = chunk("ucfb", join({skeleton(), model(), collision()}));
    const UcfbNode root = parse_ucfb(file);

    const CollisionMesh mesh = read_collision_mesh(*root.child("coll"));
    CHECK(mesh.model == "test_prop" && mesh.bone == "root" && mesh.vertices.size() == 5);
    CHECK(mesh.triangles.size() == 3);  // the quad fanned into two, and the triangle
    CHECK(mesh.triangles[1] == (std::array<uint32_t, 3>{0, 2, 3}) && mesh.triangles[2] == (std::array<uint32_t, 3>{3, 2, 4}));

    const CollisionPrimitives prims = read_collision_primitives(*root.child("prim"));
    CHECK(prims.model == "test_prop" && prims.primitives.size() == 3);
    const CollisionPrimitive& crate = prims.primitives[0];
    CHECK(crate.parent == "child" && crate.shape == CollisionPrimitive::box && crate.size[0] == 0.5f);
    CHECK(crate.stops('s') && crate.stops('o') && crate.stops('v'));  // no flags: everything
    CHECK(prims.primitives[1].stops('s') && prims.primitives[1].stops('o') && !prims.primitives[1].stops('v'));
    CHECK(!prims.primitives[2].stops('s') && !prims.primitives[2].stops('o'));
    CHECK(!crate.flags() && prims.primitives[1].flags() == "so");
    CollisionPrimitive named;
    for (const char* none : {"p_set_piece", "p_vehicle", "p_ollision", "p_-", "p_cube1"}) {
        named.name = none;
        CHECK(!named.flags());
    }
    named.name = "p_so-collision";  // Geonosis's hangar
    CHECK(named.flags() == "so" && named.stops('s') && !named.stops('v'));

    AssetLibrary library;
    library.add(file);
    CHECK(library.collision_mesh("TEST_PROP") && library.collision_primitives("test_prop"));
    const std::vector<CollisionTriangle> triangles = model_collision(library, "test_prop");
    // Mesh, crate, 12-sided cylinder (sides and caps), and the vehicles-only wall.
    CHECK(triangles.size() == 3 + 12 + 48 + 12);
    for (size_t i = 63; i < triangles.size(); ++i) {
        CHECK(!triangles[i].soldiers && !triangles[i].ordnance && triangles[i].vehicles);
    }
    // A class listing what its soldiers and ordnance meet (Naboo's
    // buildings: the mesh; their boxes are for vehicles).
    OdfClass building;
    building.properties = {{odf_hash("VehicleCollision"), "p_crate"},
                           {odf_hash("SoldierCollision"), "CollisionMesh"},
                           {odf_hash("OrdnanceCollision"), "CollisionMesh"},
                           {odf_hash("OrdnanceCollision"), "p_-so-trunk"}};
    const CollisionUse use = collision_use(building);
    CHECK(use.soldiers == std::vector<std::string>{"collisionmesh"});
    CHECK(use.ordnance == (std::vector<std::string>{"collisionmesh", "p_-so-trunk"}));
    const std::vector<CollisionTriangle> listed = model_collision(library, "test_prop", use);
    // The mesh and the trunk; the crate for vehicles only; not the wall.
    CHECK(listed.size() == 3 + 12 + 48);
    CHECK(listed[0].soldiers && listed[0].ordnance && !listed[0].vehicles);
    CHECK(!listed[3].soldiers && !listed[3].ordnance && listed[3].vehicles);
    CHECK(!listed[15].soldiers && listed[15].ordnance && !listed[15].vehicles);
    // VehicleCollisionOnly (Geonosis's rock clusters, and its crashed Techno
    // Union ship with VehicleCollision CLEAR too): the crate, which has no
    // flags, stops vehicles and nothing else, so shots and soldiers meet the
    // mesh and the trunk only, not a box wider than the model.
    OdfClass hull;
    hull.properties = {{odf_hash("VehicleCollision"), "CLEAR"}, {odf_hash("VehicleCollisionOnly"), "p_crate"}};
    CHECK(odf_property_name(odf_hash("VehicleCollisionOnly")) == "VehicleCollisionOnly");
    const CollisionUse hull_use = collision_use(hull);
    CHECK(hull_use.vehicles_only == std::vector<std::string>{"p_crate"});
    const std::vector<CollisionTriangle> hulled = model_collision(library, "test_prop", hull_use);
    CHECK(hulled.size() == 3 + 12 + 48);  // mesh, crate, trunk; the wall's vehicles were cleared
    CHECK(hulled[0].soldiers && hulled[0].ordnance && !hulled[0].vehicles);
    for (size_t i = 3; i < 15; ++i) {
        CHECK(!hulled[i].soldiers && !hulled[i].ordnance && hulled[i].vehicles);
    }
    CHECK(hulled[15].soldiers && hulled[15].ordnance && !hulled[15].vehicles);
    OdfClass rocks;
    rocks.properties = {{odf_hash("VehicleCollisionOnly"), "p_crate"}};
    const std::vector<CollisionTriangle> rock = model_collision(library, "test_crate", collision_use(rocks));
    CHECK(rock.size() == 12 + 12);
    for (const CollisionTriangle& t : rock) {
        CHECK(!t.soldiers && !t.ordnance && t.vehicles);
    }
    // Without a mesh, the crate stops everything: 1 m up from the root; the
    // ramp ("p_v-": Geonosis's hangar's kind of name) stops vehicles only.
    const std::vector<CollisionTriangle> alone = model_collision(library, "test_crate");
    CHECK(alone.size() == 12 + 12);
    float low = 1e9f, high = -1e9f;
    for (size_t i = 0; i < 12; ++i) {
        const CollisionTriangle& t = alone[i];
        for (const auto& p : {t.a, t.b, t.c}) {
            low = std::min(low, p[1]);
            high = std::max(high, p[1]);
        }
        CHECK(t.soldiers && t.ordnance && t.vehicles);
    }
    for (size_t i = 12; i < alone.size(); ++i) {
        CHECK(!alone[i].soldiers && !alone[i].ordnance && alone[i].vehicles);
    }
    CHECK(low == 0.5f && high == 1.5f);
    // The trunk is 4 m tall, centered 1 m up: -1..3.
    low = 1e9f;
    for (size_t i = 15; i < 63; ++i) {
        low = std::min({low, triangles[i].a[1], triangles[i].b[1], triangles[i].c[1]});
        CHECK(triangles[i].soldiers && triangles[i].ordnance);
    }
    CHECK(low == -1.0f);
    // The ball: 6 rings of 8 sides (degenerate ones at the poles included),
    // 2 m round its middle 1 m up: -1..3; the stray adds nothing.
    const std::vector<CollisionTriangle> ball = model_collision(library, "test_ball");
    CHECK(ball.size() == 6 * 8 * 2);
    low = 1e9f, high = -1e9f;
    for (const CollisionTriangle& t : ball) {
        for (const auto& p : {t.a, t.b, t.c}) {
            low = std::min(low, p[1]);
            high = std::max(high, p[1]);
        }
    }
    CHECK(std::abs(low + 1) < 1e-5f && std::abs(high - 3) < 1e-5f);
}

// The walls a model draws: an upright quad's two triangles, both ways
// round, stopping soldiers only; a flat one (a floor) gives none.
void test_drawn_walls() {
    const Bytes file = chunk("ucfb", join({skeleton(), model(), model("test_wall", true)}));
    AssetLibrary library;
    library.add(file);
    CHECK(drawn_walls(library, "test_prop").empty());
    const std::vector<CollisionTriangle> walls = drawn_walls(library, "test_wall");
    CHECK(walls.size() == 4);
    for (const CollisionTriangle& t : walls) {
        CHECK(t.soldiers && !t.ordnance && !t.vehicles);
        CHECK(t.a[2] == 0.5f && t.b[2] == 0.5f && t.c[2] == 0.5f);
    }
    CHECK(walls[0].b == walls[1].c && walls[0].c == walls[1].b);
    CHECK(drawn_walls(library, "no_such_model").empty());
}

void test_model() {
    const Bytes file = chunk("ucfb", join({texture(), skeleton(), model()}));
    const UcfbNode root = parse_ucfb(file);

    const Model m = read_model(*root.child("modl"));
    CHECK(m.name == "test_prop" && m.segments.size() == 1);
    const ModelSegment& s = m.segments[0];
    CHECK(s.bone == "child" && s.render_type == "Normal" && s.textures[0] == "Leaf" && s.textures[1].empty());
    CHECK(s.flags == (material_hardedged | material_doublesided));
    CHECK(s.diffuse == (std::array<uint8_t, 4>{64, 128, 255, 255}));
    CHECK(s.positions.size() == 4 && s.positions[3] == (std::array<float, 3>{3, 0.5f, 1}));
    CHECK(s.uvs[1] == (std::array<float, 2>{1, 0}) && s.normals[2][1] == 1);
    CHECK(s.colors.size() == 4 && s.colors[0] == (std::array<uint8_t, 4>{30, 20, 10, 255}));  // RGB, opaque
    CHECK(s.baked_lighting);
    CHECK(s.triangles == (std::vector<uint32_t>{0, 1, 2, 2, 1, 3}));

    const Skeleton skel = read_skeleton(*root.child("skel"));
    CHECK(skel.model == "test_prop" && skel.bones.size() == 3 && skel.bones[2].parent == "child");
    const Transform tip = skel.model_transform("tip");
    CHECK(tip.position == (std::array<float, 3>{2, 2, 4}) && tip.rotation[2] == 1 && tip.rotation[6] == -1);
    CHECK(tip.apply({0, 0, 1}) == (std::array<float, 3>{1, 2, 4}));
    const Transform none = skel.model_transform("nope");
    CHECK(none.position == (std::array<float, 3>{0, 0, 0}) && none.rotation[0] == 1);

    const auto image = read_texture(*root.child("tex_"));
    CHECK(image && image->width == 2 && image->height == 2);
    CHECK(image && image->pixels[0] == 3 && image->pixels[2] == 1 && image->pixels[3 * 4 + 3] == 240);

    // Export: names are case-insensitive; the texture goes next to the
    // model folder.
    AssetLibrary library;
    library.add(file);
    CHECK(library.model("TEST_PROP") != nullptr && library.texture("LEAF") != nullptr);
    CHECK(library.skeleton("test_prop") != nullptr && library.model("missing") == nullptr);
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "swbfo_bf2_model_test";
    std::filesystem::remove_all(dir);
    std::set<std::string> written;
    const ModelExport result = export_model(library, "Test_Prop", dir / "models", dir / "textures", written);
    CHECK(result.segments == 1 && result.skipped == 0 && result.missing_textures.empty());
    CHECK(written.contains("leaf") && std::filesystem::exists(dir / "textures" / "leaf.png"));
    std::ifstream in(dir / "models" / "test_prop.gltf");
    std::stringstream gltf;
    gltf << in.rdbuf();
    in.close();
    const std::string json = gltf.str();
    CHECK(json.find(R"("uri":"../textures/leaf.png")") != std::string::npos);
    CHECK(json.find(R"("alphaMode":"MASK")") != std::string::npos);
    CHECK(json.find(R"("doubleSided":true)") != std::string::npos);
    CHECK(json.find("COLOR_0") != std::string::npos);
    CHECK(json.find("KHR_materials_unlit") != std::string::npos);  // baked lighting
    // The quad sits at Battlefront x 2..3, z 0..1, through "child" (turned
    // 90 degrees about y, at (2, 2, 3)): model x = 2 - z = 1..2 (Battlefront's
    // x is the game's), z = 3 + x = 5..6.
    CHECK(json.find(R"("min":[1,2.5,5],"max":[2,2.5,6])") != std::string::npos);
    std::filesystem::remove_all(dir);
}

// Bug report 194: a vehicle's wheels and treads, as Battlefront II scrolls
// them. Its ODF's WheelSections (the Hailfire's two hoops; one moving nothing
// left out), and what each wheel node draws: the segments hanging from it,
// else the texture named most like it (the snail tank's treads, skinned to
// its body's root bone).
void test_wheels() {
    OdfClass hailfire;
    hailfire.properties = {{odf_hash("WheelSection"), "1"},       {odf_hash("WheelTexture"), "wheel_left"},
                           {odf_hash("WheelVelocToU"), "0.4"},    {odf_hash("WheelOmegaToU"), "-1.1"},
                           {odf_hash("WheelSection"), "2"},       {odf_hash("WheelTexture"), "wheel_right"},
                           {odf_hash("WheelVelocToU"), "0.4"},    {odf_hash("WheelOmegaToU"), "1.1"},
                           {odf_hash("WheelSection"), "3"},       {odf_hash("WheelTexture"), "still"},
                           {odf_hash("WeaponSection"), "1"},      {odf_hash("WheelVelocToV"), "0"}};
    const std::vector<OdfWheel> wheels = vehicle_wheels(hailfire);
    CHECK(wheels.size() == 2);
    if (wheels.size() == 2) {
        CHECK(wheels[0].node == "wheel_left" && wheels[0].veloc_to_u == 0.4 && wheels[0].omega_to_u == -1.1);
        CHECK(wheels[0].veloc_to_v == 0 && wheels[0].omega_to_v == 0);
        CHECK(wheels[1].node == "wheel_right" && wheels[1].omega_to_u == 1.1);
    }
    OdfClass snail;
    snail.properties = {{odf_hash("WheelSection"), "1"}, {odf_hash("WheelTexture"), "cis_tank_tread_tracks"},
                        {odf_hash("WheelVelocToV"), "-0.8333333"}, {odf_hash("WheelOmegaToV"), "0"}};
    const std::vector<OdfWheel> treads = vehicle_wheels(snail);
    CHECK(treads.size() == 1 && treads[0].node == "cis_tank_tread_tracks" && std::abs(treads[0].veloc_to_v + 0.8333333) < 1e-9);
    CHECK(vehicle_wheels(OdfClass{}).empty());
    CHECK(odf_property_name(odf_hash("WheelVelocToU")) == "WheelVelocToU");

    // A tank: its body (two segments, on "root") and its treads (one, also
    // on "root", as the snail tank's are skinned to baseroot).
    const Bytes tank = chunk("modl", join({chunk("NAME", text("test_tank")), segment_chunk("Tank_Body", "root"),
                                           segment_chunk("tank_body", "root"),
                                           segment_chunk("Tank_Tread_Track", "root")}));
    const Bytes file = chunk("ucfb", join({skeleton(), model(), tank}));
    AssetLibrary library;
    library.add(file);
    CHECK(wheel_materials(library, "test_prop", "CHILD") == std::vector<std::string>{"leaf"});
    CHECK(wheel_materials(library, "test_prop", "tip").empty());  // its only texture is its primary one
    CHECK(wheel_materials(library, "test_tank", "tank_tread_tracks") == std::vector<std::string>{"tank_tread_track"});
    CHECK(wheel_materials(library, "test_tank", "turret").empty());
    CHECK(wheel_materials(library, "test_tank", "root") == (std::vector<std::string>{"tank_body", "tank_tread_track"}));
    CHECK(wheel_materials(library, "no_such_model", "child").empty());
}

// A pose's bone's world place (FK over the skeleton, the clip's turns and
// translations at `frame`; the whole body, dummyroot, left at rest).
swbfo::Vec3 world_at(const AnimationSkeleton& skeleton, const Animation& clip, uint32_t frame, const char* bone) {
    std::vector<swbfo::Quat> rotation(skeleton.joints.size());
    std::vector<swbfo::Vec3> position(skeleton.joints.size());
    for (size_t i = 0; i < skeleton.joints.size(); ++i) {
        const AnimationJoint& j = skeleton.joints[i];
        swbfo::Quat r = j.rotation;
        swbfo::Vec3 t = j.translation;
        if (const AnimationTrack* track = clip.track(j.hash)) {
            if (!track->rotations.empty()) r = track->rotations[frame];
            if (!track->translations.empty()) t = track->translations[frame];
        }
        const int p = j.parent_hash == 0 ? -1 : skeleton.find(j.parent_hash);
        rotation[i] = p < 0 ? r : rotation[size_t(p)] * r;
        position[i] = p < 0 ? t : position[size_t(p)] + swbfo::rotate(rotation[size_t(p)], t);
    }
    return position[size_t(skeleton.find(name_hash(bone)))];
}

// The owner, 2026-12-28 ("fix the body proportions for all of them"): a
// bodysuit plays the human clips at its own proportions. A leg of the
// human's (hips 1 m up, thigh and shin 0.45 m) and a body half as tall
// (hips 0.5 m, a 0.3 m thigh and a 0.15 m shin), the knee bent: the turns
// carry over as they are, every bone keeps the body's length (the clip's
// shin translation is the human's), the hips drop half as far (its hip
// height over the human's), the hold point moves half as far from its own
// rest; and planted, the hips go as low as its own shorter shin lets its
// foot stay on the floor (moved half the human's drop, it stood in it).
void test_fit_clip_to_body() {
    using swbfo::Quat;
    using swbfo::Vec3;
    const auto joint = [](const char* name, const char* parent, Vec3 t) {
        return AnimationJoint{name_hash(name), parent[0] ? name_hash(parent) : 0u, Quat{}, t};
    };
    const AnimationSkeleton human{{joint("dummyroot", "", {}), joint("bone_root", "dummyroot", {0, 1.0f, 0}),
                                   joint("bone_pelvis", "bone_root", {}),
                                   joint("bone_l_thigh", "bone_pelvis", {0.1f, -0.1f, 0}),
                                   joint("bone_l_calf", "bone_l_thigh", {0, -0.45f, 0}),
                                   joint("bone_l_foot", "bone_l_calf", {0, -0.45f, 0}),
                                   joint("bone_r_hand", "bone_root", {-0.5f, 0.4f, 0}),
                                   joint("hp_weapons", "bone_r_hand", {-0.15f, 0, 0})}};
    const AnimationSkeleton body{{joint("dummyroot", "", {}), joint("bone_root", "dummyroot", {0, 0.5f, 0}),
                                  joint("bone_pelvis", "bone_root", {}),
                                  joint("bone_l_thigh", "bone_pelvis", {0.05f, -0.05f, 0}),
                                  joint("bone_l_calf", "bone_l_thigh", {0, -0.3f, 0}),
                                  joint("bone_l_foot", "bone_l_calf", {0, -0.15f, 0}),
                                  joint("bone_r_hand", "bone_root", {-0.25f, 0.2f, 0}),
                                  joint("hp_weapons", "bone_r_hand", {-0.1f, 0, 0})}};
    CHECK(std::abs(hip_height_ratio(body, human) - 0.5f) < 1e-5f);
    // Frame 0 at rest; frame 1 the thigh 30 degrees forward, the knee bent
    // 90 back, the human's hips down so its foot stays on the floor.
    const float pi = 3.14159265f;
    const auto about_x = [](float a) { return Quat{std::cos(a / 2), std::sin(a / 2), 0, 0}; };
    const float drop = 0.9f - 0.45f * std::cos(pi / 6) - 0.45f * std::cos(pi / 3);
    Animation clip{name_hash("human_rifle_crouch_idle_emote_full"), 2, {}};
    clip.tracks.push_back({name_hash("bone_root"), {Quat{}, Quat{}}, {{0, 1.0f, 0}, {0, 1.0f - drop, 0.1f}}});
    clip.tracks.push_back({name_hash("bone_l_thigh"), {Quat{}, about_x(pi / 6)}, {{0.1f, -0.1f, 0}, {0.1f, -0.1f, 0}}});
    clip.tracks.push_back({name_hash("bone_l_calf"), {Quat{}, about_x(-pi / 2)}, {{0, -0.45f, 0}, {0, -0.45f, 0}}});
    clip.tracks.push_back({name_hash("hp_weapons"), {Quat{}, Quat{}}, {{-0.15f, 0, 0}, {-0.15f, -0.6f, 0}}});
    CHECK(std::abs(world_at(human, clip, 1, "bone_l_foot").y) < 1e-4f);  // (the human's own foot on the floor)

    const Animation fitted = fit_clip_to_body(body, human, clip);
    CHECK(fitted.frame_count == 2 && fitted.tracks.size() == clip.tracks.size());
    const AnimationTrack* calf = fitted.track(name_hash("bone_l_calf"));
    CHECK(calf != nullptr && calf->translations.empty() && calf->rotations.size() == 2);
    if (calf != nullptr && calf->rotations.size() == 2) {
        CHECK(std::abs(calf->rotations[1].x - about_x(-pi / 2).x) < 1e-6f);  // its turn as the clip's
    }
    const AnimationTrack* hips = fitted.track(name_hash("bone_root"));
    CHECK(hips != nullptr && hips->translations.size() == 2);
    if (hips != nullptr && hips->translations.size() == 2) {
        CHECK(std::abs(hips->translations[0].y - 0.5f) < 1e-5f);
        CHECK(std::abs(hips->translations[1].y - (0.5f - drop / 2)) < 1e-5f);
        CHECK(std::abs(hips->translations[1].z - 0.05f) < 1e-5f);
    }
    const AnimationTrack* hold = fitted.track(name_hash("hp_weapons"));
    CHECK(hold != nullptr && hold->translations.size() == 2);
    if (hold != nullptr && hold->translations.size() == 2) {
        CHECK(std::abs(hold->translations[0].x + 0.1f) < 1e-5f && std::abs(hold->translations[1].y + 0.3f) < 1e-5f);
    }
    // Its bones at its own lengths, bent: the foot 0.15 m from the knee.
    const Vec3 knee = world_at(body, fitted, 1, "bone_l_calf");
    const Vec3 foot = world_at(body, fitted, 1, "bone_l_foot");
    CHECK(std::abs(swbfo::length(foot - knee) - 0.15f) < 1e-4f);
    // Half the human's drop: its foot 2.7 cm in the floor.
    CHECK(world_at(body, fitted, 1, "bone_l_foot").y < -0.02f);

    const Animation planted = fit_clip_to_body(body, human, clip, &clip);
    CHECK(std::abs(world_at(body, planted, 0, "bone_l_foot").y) < 1e-4f);
    CHECK(std::abs(world_at(body, planted, 1, "bone_l_foot").y) < 1e-4f);
    CHECK(std::abs(world_at(body, planted, 1, "bone_root").z - 0.05f) < 1e-5f);  // forward as far as unplanted
    // A clip that doesn't move its hips (a droid's crouch) planted by the
    // human's: its hips given a track, lowered.
    Animation still = clip;
    still.tracks.erase(still.tracks.begin());
    const Animation lowered = fit_clip_to_body(body, human, still, &clip);
    CHECK(lowered.track(name_hash("bone_root")) != nullptr);
    CHECK(std::abs(world_at(body, lowered, 1, "bone_l_foot").y) < 1e-4f);
}

} // namespace

int main() {
    try {
        test_model();
        test_collision();
        test_drawn_walls();
        test_wheels();
        test_fit_clip_to_body();
    } catch (const std::exception& error) {
        std::printf("FAIL: %s\n", error.what());
        ++failures;
    }
    if (failures == 0) {
        std::printf("model_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
