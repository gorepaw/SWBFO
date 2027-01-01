// Object templates and appearances' collision, read from a small synthetic
// TRE archive (no game data): what export-city places and what it collides.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "swg/appearance.h"
#include "swg/appearance_collision.h"
#include "swg/city_export.h"
#include "swg/datatable.h"
#include "swg/gltf.h"
#include "swg/object_template.h"
#include "swg/particle_effect.h"
#include "swg/static_mesh.h"
#include "swg/texture_renderer.h"
#include "swg/tre_archive.h"
#include "swg/tre_library.h"
#include "swg/world_snapshot.h"
#include "swbfo/core/world.h"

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

Bytes text(const std::string& s) {
    Bytes out(s.begin(), s.end());
    out.push_back(0);
    return out;
}

Bytes floats(const std::vector<float>& values) {
    Bytes out(values.size() * 4);
    std::memcpy(out.data(), values.data(), out.size());
    return out;
}

// A template parameter: its name, whether it's set here, and its value.
Bytes parameter(const std::string& name, const std::string* value) {
    Bytes out = text(name);
    out.push_back(value != nullptr ? 1 : 0);
    const Bytes v = text(value != nullptr ? *value : "");
    out.insert(out.end(), v.begin(), v.end());
    return chunk("XXXX", out);
}

// A shared static template (STAT > SHOT), deriving from `base` if given.
Bytes object_template(const std::string& base, const std::string* appearance, const std::string* portal_layout) {
    std::vector<Bytes> shot;
    if (!base.empty()) {
        shot.push_back(form("DERV", {chunk("XXXX", text(base))}));
    }
    shot.push_back(form("0007", {parameter("objectName", nullptr), parameter("appearanceFilename", appearance),
                                 parameter("portalLayoutFilename", portal_layout)}));
    std::vector<Bytes> stat;
    if (!base.empty()) {
        stat.push_back(form("DERV", {chunk("XXXX", text(base))}));
    }
    stat.push_back(form("0000", {}));
    stat.push_back(form("SHOT", shot));
    return form("STAT", stat);
}

// A shared creature template (SCOT, its own parameters and then a SHOT's),
// setting its collision radius or not, and its gender or not.
Bytes creature_template(const std::string& base, const float* radius, const int* gender = nullptr) {
    Bytes value = text("collisionRadius");
    value.push_back(radius != nullptr ? 1 : 0);
    value.push_back(' ');
    if (radius != nullptr) {
        const Bytes f = floats({*radius});
        value.insert(value.end(), f.begin(), f.end());
    }
    Bytes sex = text("gender");
    sex.push_back(gender != nullptr ? 1 : 0);
    sex.push_back(' ');
    for (int i = 0; i < 4; ++i) {
        sex.push_back(gender != nullptr ? uint8_t(uint32_t(*gender) >> (8 * i)) : 0);
    }
    std::vector<Bytes> scot;
    if (!base.empty()) {
        scot.push_back(form("DERV", {chunk("XXXX", text(base))}));
    }
    scot.push_back(form("0013", {chunk("XXXX", sex), chunk("XXXX", value)}));
    scot.push_back(form("STOT", {form("0007", {}), form("SHOT", {form("0009", {parameter("objectName", nullptr)})})}));
    return form("SCOT", scot);
}

Bytes box_extent(float lo, float hi) {
    return form("EXBX", {form("0001", {form("EXSP", {form("0001", {chunk("SPHR", floats({0, 0, 0, hi}))})}),
                                       chunk("BOX ", floats({hi, hi, hi, lo, lo, lo}))})});
}

// A mesh whose APPR bounds it with one box and collides with `collision`.
Bytes mesh_with(const Bytes& collision) {
    return form("MESH", {form("0005", {form("APPR", {form("0003", {box_extent(-5, 5), collision, form("HPTS", {})})})})});
}

void put_u32(Bytes& out, uint32_t value) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<uint8_t>(value >> (8 * i)));
    }
}

void write_tre(const std::filesystem::path& path, const std::vector<std::pair<std::string, Bytes>>& files) {
    Bytes data, toc, names;
    uint32_t offset = 36;
    for (const auto& [name, contents] : files) {
        put_u32(toc, 0);
        put_u32(toc, static_cast<uint32_t>(contents.size()));
        put_u32(toc, offset);
        put_u32(toc, tre_compressor_none);
        put_u32(toc, 0);
        put_u32(toc, static_cast<uint32_t>(names.size()));
        names.insert(names.end(), name.begin(), name.end());
        names.push_back(0);
        data.insert(data.end(), contents.begin(), contents.end());
        offset += static_cast<uint32_t>(contents.size());
    }
    Bytes out{'E', 'E', 'R', 'T', '5', '0', '0', '0'};
    put_u32(out, static_cast<uint32_t>(files.size()));
    put_u32(out, offset);
    put_u32(out, tre_compressor_none);
    put_u32(out, static_cast<uint32_t>(toc.size()));
    put_u32(out, tre_compressor_none);
    put_u32(out, static_cast<uint32_t>(names.size()));
    put_u32(out, static_cast<uint32_t>(names.size()));
    out.insert(out.end(), data.begin(), data.end());
    out.insert(out.end(), toc.begin(), toc.end());
    out.insert(out.end(), names.begin(), names.end());
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(out.data()),
                                                static_cast<std::streamsize>(out.size()));
}

double signed_volume(const std::vector<std::array<Vec3, 3>>& triangles) {
    double volume = 0;
    for (const auto& t : triangles) {
        volume += dot(t[0], cross(t[1], t[2])) / 6.0;
    }
    return volume;
}

void test_templates_and_collision() {
    const std::string crate = "appearance/crate.msh", pob = "appearance/house.pob";
    const float person_radius = 0.5f, beast_radius = 1.7f;
    const int male = 0, female = 1;
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_city_export_test";
    std::filesystem::create_directories(dir);
    write_tre(dir / "test.tre",
              {
                  {"object/base/shared_base.iff", object_template("", &crate, nullptr)},
                  // Sets nothing itself: its base's appearance applies.
                  {"object/shared_derived.iff", object_template("object/base/shared_base.iff", nullptr, nullptr)},
                  {"object/shared_house.iff", object_template("object/base/shared_base.iff", nullptr, &pob)},
                  {"appearance/crate.apt", form("APT ", {form("0000", {chunk("NAME", text(crate))})})},
                  {crate, mesh_with(box_extent(-1, 1))},
                  // Two boxes, in a component extent holding a composite.
                  {"appearance/pair.msh",
                   mesh_with(form("CMPT", {form("0000", {form("CPST", {form("0000", {box_extent(0, 1), box_extent(2, 3)})})})}))},
                  // A detail extent: its first box only bounds the second.
                  {"appearance/detail.msh",
                   mesh_with(form("DTAL", {form("0000", {form("CPST", {form("0000", {box_extent(-9, 9), box_extent(0, 2)})})})}))},
                  {"appearance/none.msh", mesh_with(form("NULL", {}))},
                  {"object/creature/shared_base_creature.iff", creature_template("", &person_radius, &male)},
                  // Mara Jade's: a woman, her body her own.
                  {"object/mobile/shared_woman.iff", creature_template("object/creature/shared_base_creature.iff", nullptr, &female)},
                  {"object/mobile/shared_beast.iff", creature_template("object/creature/shared_base_creature.iff", &beast_radius)},
                  {"object/mobile/shared_person.iff", creature_template("object/creature/shared_base_creature.iff", nullptr)},
                  // A customization list's item markers ("\x01VCCP", no
                  // terminator) and its empty end chunk, as the dressed
                  // officers' _m_2 to _m_6 have them: skipped, not an error.
                  {"object/mobile/shared_officer.iff",
                   form("SCOT", {form("DERV", {chunk("XXXX", text("object/creature/shared_base_creature.iff"))}),
                                 form("0013", {}),
                                 form("STOT", {form("0007", {chunk("XXXX", Bytes{1, 'V', 'C', 'C', 'P'}),
                                                             form("PCCV", {chunk("XXXX", text("variableName"))}),
                                                             chunk("XXXX", Bytes{})})})})},
              });
    {
        TreLibrary library(dir);
        ObjectTemplates templates(library);
        CHECK(templates.shared("object/shared_derived.iff").appearance == crate);
        CHECK(templates.shared("object/shared_derived.iff").portal_layout.empty());
        CHECK(templates.shared("object/shared_house.iff").portal_layout == pob);
        CHECK(templates.shared("object/shared_house.iff").appearance == crate);
        // A creature's collision radius, its own or its base's.
        CHECK(templates.shared("object/mobile/shared_beast.iff").collision_radius == beast_radius);
        CHECK(templates.shared("object/mobile/shared_person.iff").collision_radius == person_radius);
        CHECK(templates.shared("object/shared_house.iff").collision_radius == 0);
        CHECK(templates.shared("object/mobile/shared_officer.iff").collision_radius == person_radius);
        // A creature's gender, its own or its base's; none for a house.
        CHECK(templates.shared("object/mobile/shared_woman.iff").gender == 1);
        CHECK(templates.shared("object/mobile/shared_woman.iff").collision_radius == person_radius);
        CHECK(templates.shared("object/mobile/shared_person.iff").gender == 0);
        CHECK(templates.shared("object/shared_house.iff").gender == -1);

        AppearanceCollisions collisions(library);
        // A 2 m box through the redirect, facing outward: 8 m3.
        const AppearanceCollision box = collisions.load("appearance/crate.apt");
        CHECK(box.solids.size() == 12 && std::abs(signed_volume(box.solids) - 8) < 1e-3);
        // Mirrored into glTF space: x from -1 to 1 still, the top facing up.
        bool top_up = false;
        for (const auto& t : box.solids) {
            top_up |= t[0].y == 1 && t[1].y == 1 && t[2].y == 1 && cross(t[1] - t[0], t[2] - t[0]).y > 0;
        }
        CHECK(top_up);
        CHECK(std::abs(signed_volume(collisions.load("appearance/pair.msh").solids) - 2) < 1e-3);
        const AppearanceCollision detail = collisions.load("appearance/detail.msh");
        CHECK(detail.solids.size() == 12 && std::abs(signed_volume(detail.solids) - 8) < 1e-3);
        CHECK(collisions.load("appearance/none.msh").solids.empty());
        CHECK(collisions.skipped().empty());
    }
    std::filesystem::remove_all(dir);
}

void test_floor_collision() {
    // One triangle, wound clockwise from above in SWG space; its first edge
    // a doorway, the others walls.
    FloorMesh floor;
    floor.vertices = {{0, 0, 0}, {4, 0, 0}, {0, 0, 4}};
    FloorMesh::Triangle t;
    t.corners = {0, 1, 2};
    t.neighbors = {-1, -1, -1};
    t.crossable = {true, false, false};
    t.portal = {-1, -1, -1};
    floor.triangles = {t};
    AppearanceCollision out;
    add_floor_collision(floor, Mat4{}, out, 3);
    CHECK(out.floors.size() == 1);
    const auto& f = out.floors[0];
    CHECK(cross(f[1] - f[0], f[2] - f[0]).y > 0);  // facing up
    // Two walls, each facing both ways: 2 quads of 2 triangles each.
    CHECK(out.walls.size() == 8);
    for (const auto& w : out.walls) {
        CHECK(std::max({w[0].y, w[1].y, w[2].y}) == 3);
    }
}

// A switching texture shader (a screen's frames): its first frame's main texture.
void test_switching_shader() {
    Bytes first(4);
    std::memcpy(first.data(), "NIAM", 4);
    const Bytes path = text("texture/screen_1.dds");
    first.insert(first.end(), path.begin(), path.end());
    const Bytes shader = form("SWTS", {form("0000", {chunk("NAME", text("shader/screen.sht")), chunk("TEXT", first)})});
    CHECK(shader_main_texture(shader) == "texture/screen_1.dds");
}

// A customizable shader: a skin color shared by the body, a garment's own
// second color, the shader's default for a factor no palette sets; an owner
// proxy shader; a palette.
void test_shader_colors() {
    const auto pal = [](const std::string& variable, uint8_t flag, const char* tag, const std::string& palette,
                        int32_t index) {
        Bytes out = text(variable);
        out.push_back(flag);
        out.insert(out.end(), tag, tag + 4);
        const Bytes path = text(palette);
        out.insert(out.end(), path.begin(), path.end());
        const auto* b = reinterpret_cast<const uint8_t*>(&index);
        out.insert(out.end(), b, b + 4);
        return chunk("PAL ", out);
    };
    // TFNS: BLCK opaque black, HUEB white (tags and colors little-endian).
    const Bytes names{'K', 'C', 'L', 'B', 0, 0, 0, 0xff, 'B', 'E', 'U', 'H', 0xff, 0xff, 0xff, 0xff};
    const Bytes shader = form(
        "CSHD",
        {form("0001", {form("SSHT", {form("0000", {form("TFNS", {chunk("0000", names)})})}),
                       form("TFAC", {pal("index_color_skin", 0, "NIAM", "palette\\skin.pal", 3),
                                     pal("index_color_1", 1, "BEUH", "palette/cloth.pal", 124)})})});
    const ShaderCustomization colors = parse_shader_customization(shader);
    CHECK(colors.colors.size() == 2);
    CHECK(colors.colors[0].variable == "index_color_skin" && colors.colors[0].shared &&
          colors.colors[0].factor == "MAIN" && colors.colors[0].palette == "palette/skin.pal" &&
          colors.colors[0].default_index == 3);
    CHECK(colors.colors[1].variable == "index_color_1" && !colors.colors[1].shared &&
          colors.colors[1].factor == "HUEB" && colors.colors[1].default_index == 124);
    CHECK(colors.factor_defaults.size() == 2);
    CHECK((colors.factor_defaults[0] == std::pair<std::string, uint32_t>("BLCK", 0xff000000)));
    CHECK((colors.factor_defaults[1] == std::pair<std::string, uint32_t>("HUEB", 0xffffffff)));
    CHECK(colors.two_colors());
    CHECK(colors.owner_proxy.empty());

    const ShaderCustomization proxy = parse_shader_customization(form("OPST", {form("0000", {chunk("INFO", text("body"))})}));
    CHECK(proxy.owner_proxy == "body" && proxy.colors.empty() && !proxy.two_colors());

    Bytes palette{'R', 'I', 'F', 'F', 16, 0, 0, 0, 'P', 'A', 'L', ' ', 'd', 'a', 't', 'a', 8, 0, 0, 0, 0, 3, 2, 0,
                  10, 20, 30, 0, 200, 100, 50, 0};
    const auto entries = parse_palette(palette);
    CHECK(entries.size() == 2);
    CHECK(entries.size() == 2 && entries[0] == (std::array<uint8_t, 3>{10, 20, 30}) &&
          entries[1] == (std::array<uint8_t, 3>{200, 100, 50}));
    palette.resize(28);
    bool threw = false;
    try {
        parse_palette(palette);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

// How an effect blends, by its first pass's DATA (and a clipping pixel
// program), and a shader's effect.
void test_effect_blend() {
    const auto effect = [](uint8_t depth_write, uint8_t blend, uint8_t source, uint8_t destination,
                           const std::string& program) {
        Bytes data(56, 0);
        data[5] = depth_write, data[7] = blend, data[9] = source, data[10] = destination, data[17] = 0x0f;
        Bytes program_data{2};
        const Bytes path = text(program);
        program_data.insert(program_data.end(), path.begin(), path.end());
        return form("EFCT", {form("0001", {chunk("DATA", {6, 0}),
                                           form("IMPL", {form("0005", {form("PASS", {form("0009", {
                                               chunk("DATA", data),
                                               form("PPSH", {form("0001", {chunk("DATA", program_data)})})})})})})})});
    };
    CHECK(effect_blend(effect(1, 0, 4, 5, "pixel_program/a_simple.psh")) == EffectBlend::opaque);
    CHECK(effect_blend(effect(0, 1, 4, 5, "pixel_program/a_alpha.psh")) == EffectBlend::alpha);
    CHECK(effect_blend(effect(0, 1, 1, 1, "pixel_program/a_emisadd.psh")) == EffectBlend::additive);
    CHECK(effect_blend(effect(0, 1, 2, 1, "pixel_program/a_modulate.psh")) == EffectBlend::additive);  // fire's
    CHECK(effect_blend(effect(1, 0, 4, 5, "pixel_program/a_punchout_ps20.psh")) == EffectBlend::cutout);

    const Bytes shader = form("CSHD", {form("0001", {form("SSHT", {form("0000", {
                                                         chunk("NAME", text("effect\\h_alpha.eft"))})})})});
    CHECK(shader_effect(shader) == "effect/h_alpha.eft");

    // An additive material, which glTF has no mode for: blended, marked in
    // its extras, unlit.
    Gltf gltf;
    gltf.materials.push_back({.name = "glow", .alpha_mode = "BLEND", .unlit = true, .additive = true});
    gltf.materials.push_back({.name = "plain"});
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "swbfo_additive_test.gltf";
    gltf.write(path);
    std::stringstream json;
    json << std::ifstream(path).rdbuf();
    const std::string text_json = json.str();
    CHECK(text_json.find(R"("alphaMode":"BLEND","extensions":{"KHR_materials_unlit":{}},"extras":{"blend":"add"}})") !=
          std::string::npos);
    CHECK(text_json.find(R"("extras")") == text_json.rfind(R"("extras")"));  // the plain one has none
    std::filesystem::remove(path);
    std::filesystem::path bin = path;
    std::filesystem::remove(bin.replace_extension(".bin"));
}

// A texture renderer: two layers (a skin copied whole, brows blended into a
// corner, drawn first-shader-last to check the drawing order), their
// textures, styles and colors.
void test_texture_renderer() {
    const auto u32 = [](Bytes& out, uint32_t v) {
        const auto* b = reinterpret_cast<const uint8_t*>(&v);
        out.insert(out.end(), b, b + 4);
    };
    const auto f32s = [](Bytes& out, std::initializer_list<float> values) {
        for (const float v : values) {
            const auto* b = reinterpret_cast<const uint8_t*>(&v);
            out.insert(out.end(), b, b + 4);
        }
    };
    const auto append = [](Bytes& out, const Bytes& more) { out.insert(out.end(), more.begin(), more.end()); };
    const auto quad = [&](float x0, float y0, float x1, float y1) {
        Bytes info, data;
        u32(info, 0x1101);
        u32(info, 4);
        f32s(data, {x0, y0, 3, 0, 0, x1, y0, 3, 1, 0, x1, y1, 3, 1, 1, x0, y1, 3, 0, 1});
        return form("VTXA", {form("0003", {chunk("INFO", info), chunk("DATA", data)})});
    };
    const auto command = [&](const char* tag, const Bytes& payload) {
        Bytes one;
        u32(one, 1);
        return form("PCMD", {form("TOPS", {chunk("INFO", one), chunk(tag, payload)})});
    };
    const auto render = [&](uint32_t shader, uint32_t buffer) {
        Bytes info, rtfc;
        u32(info, shader);
        u32(info, 1);
        u32(rtfc, buffer);
        return form("SRSC", {chunk("INFO", info), chunk("RTFC", rtfc)});
    };

    Bytes dest, textures, sstc, sst1, stfp;
    u32(dest, 128);
    u32(dest, 256);
    u32(textures, 3);
    append(textures, text("texture\\face.dds"));
    append(textures, text("texture\\brow_s01.dds"));
    append(textures, text("texture\\brow_s02.dds"));
    u32(sstc, 1);  // shader 1 (the skin): texture 0
    append(sstc, {'N', 'I', 'A', 'M'});
    u32(sstc, 0);
    u32(sst1, 0);  // shader 0 (the brows): one of textures 1 and 2
    append(sst1, {'N', 'I', 'A', 'M'});
    u32(sst1, 1);
    append(sst1, text("index_style_eyebrow"));
    u32(sst1, 2);
    stfp = {1, 0, 'N', 'I', 'A', 'M'};  // shader 1's color: skin, shared
    append(stfp, text("palette/skin.pal"));
    append(stfp, text("index_color_skin"));
    stfp.push_back(0);

    const Bytes trt = form(
        "BTRT", {form("0001", {chunk("DEST", dest),
                               form("SHTM", {chunk("NAME", text("shader\\texren_alphablend.sht")),
                                             chunk("NAME", text("shader\\texren_copy.sht"))}),
                               form("TXTS", {chunk("INFO", textures)}),
                               form("VBS ", {quad(0, 0, 1, 1), quad(0.5f, 0.25f, 0.75f, 0.5f)}),
                               form("RCMS", {render(1, 0), render(0, 1)}),
                               form("PCMS", {command("SSTC", sstc), command("SST1", sst1), command("STFP", stfp)})})});
    const TextureRenderer renderer = parse_texture_renderer(trt);
    CHECK(renderer.width == 128 && renderer.height == 256);
    CHECK(renderer.layers.size() == 2);
    if (renderer.layers.size() == 2) {
        const TextureRendererLayer& skin = renderer.layers[0];
        CHECK(skin.shader == "shader/texren_copy.sht");
        CHECK(skin.textures == std::vector<std::string>{"texture/face.dds"} && skin.style_variable.empty());
        CHECK(skin.palette == "palette/skin.pal" && skin.color_variable == "index_color_skin" && skin.color_shared);
        CHECK((skin.rect == std::array<float, 4>{0, 0, 1, 1}));
        const TextureRendererLayer& brows = renderer.layers[1];
        CHECK(brows.shader == "shader/texren_alphablend.sht");
        CHECK((brows.textures == std::vector<std::string>{"texture/brow_s01.dds", "texture/brow_s02.dds"}));
        CHECK(brows.style_variable == "index_style_eyebrow" && brows.palette.empty());
        CHECK((brows.rect == std::array<float, 4>{0.5f, 0.25f, 0.75f, 0.5f}));
        CHECK((brows.uv == std::array<float, 4>{0, 0, 1, 1}));
    }
}

// A datatable: typed columns, rows of strings, numbers and booleans.
void test_datatable() {
    Bytes columns;
    const auto put_i32 = [](Bytes& out, int32_t v) {
        const auto* b = reinterpret_cast<const uint8_t*>(&v);
        out.insert(out.end(), b, b + 4);
    };
    put_i32(columns, 3);
    for (const char* name : {"doorStyleName", "doorMoveX", "isForceField"}) {
        const Bytes t = text(name);
        columns.insert(columns.end(), t.begin(), t.end());
    }
    Bytes types;
    for (const char* type : {"s", "f", "b"}) {
        const Bytes t = text(type);
        types.insert(types.end(), t.begin(), t.end());
    }
    Bytes rows;
    put_i32(rows, 2);
    for (const auto& [name, move, force] : {std::tuple{"cantina_door", -2.1f, 0}, std::tuple{"shield", 0.0f, 1}}) {
        const Bytes t = text(name);
        rows.insert(rows.end(), t.begin(), t.end());
        const Bytes f = floats({move});
        rows.insert(rows.end(), f.begin(), f.end());
        put_i32(rows, force);
    }
    const DataTable table = parse_datatable(
        form("DTII", {form("0001", {chunk("COLS", columns), chunk("TYPE", types), chunk("ROWS", rows)})}));
    CHECK(table.columns.size() == 3 && table.rows.size() == 2);
    CHECK(table.text(0, table.column("doorStyleName")) == "cantina_door");
    CHECK(std::abs(table.number(0, table.column("doorMoveX")) + 2.1f) < 1e-6f);
    CHECK(table.number(1, table.column("isForceField")) == 1 && table.column("nothing") == -1);
}

} // namespace

// The terrain in a room: a walked floor with a diagonal edge (x + z = 2.2),
// and a drawn one beside it (x 3..4). Taken away where a cell's center is
// on the walked floor; hidden (still stood on) where the terrain stands
// above a floor (it would show through) over the cell's center (the drawn
// one's) or part of it; not where it's below (the floor covers it).
void test_room_terrain_holes() {
    const std::vector<std::array<Vec3, 3>> walked{{Vec3{0.1f, 0, 0.1f}, Vec3{2.1f, 0, 0.1f}, Vec3{0.1f, 0, 2.1f}}};
    const std::vector<std::array<Vec3, 3>> drawn{{Vec3{3, 0, 0}, Vec3{4, 0, 0}, Vec3{3, 0, 1}}};
    const core::TerrainHoles above = room_terrain_holes(walked, drawn, [](double, double) { return 1.0; });
    const core::TerrainHoles below = room_terrain_holes(walked, drawn, [](double, double) { return -1.0; });
    const auto cell = [](const core::TerrainHoles& holes, double x, double z) {
        return holes.cells[size_t(std::floor((z - holes.z0) / holes.cell)) * size_t(holes.width) +
                           size_t(std::floor((x - holes.x0) / holes.cell))];
    };
    CHECK(above.cell == 0.25);
    CHECK(above.at(1.0, 0.5) && below.at(1.0, 0.5));  // its center on the walked floor: taken away
    CHECK(cell(above, 1.875, 0.375) == 2 && !above.at(1.875, 0.375));  // a corner under its edge: hidden
    CHECK(cell(below, 1.875, 0.375) == 0);                             // unless the terrain's under it
    CHECK(cell(above, 2.125, 0.375) == 0 && cell(below, 2.125, 0.375) == 0);  // beside the edge
    CHECK(cell(above, -0.125, 1.0) == 0);                                     // beside a straight edge
    CHECK(cell(above, 3.375, 0.375) == 2 && cell(below, 3.375, 0.375) == 0);  // on the drawn floor
    CHECK(!above.at(3.375, 0.375));
    CHECK(room_terrain_holes({}, {}, [](double, double) { return 0.0; }).empty());

    // A site's cave (keep_deeper): a room 10 m under the hillside keeps the
    // terrain over it; one 4 m under (an entrance) is opened as a town's.
    const auto deep = room_terrain_holes(walked, drawn, [](double, double) { return 10.0; }, site_room_depth);
    CHECK(!deep.at(1.0, 0.5) && cell(deep, 1.0, 0.5) == 0 && cell(deep, 3.375, 0.375) == 0);
    const auto shallow = room_terrain_holes(walked, drawn, [](double, double) { return 4.0; }, site_room_depth);
    CHECK(shallow.at(1.0, 0.5) && cell(shallow, 3.375, 0.375) == 2);

    // A building's outside: a step 0.25 m under the street (walked and drawn,
    // x 10..12), a drawn porch (x 14..15) and walked ground drawn nowhere
    // (x 18..20). Taken away over the step and hidden over the porch by
    // cells' centers; not over the bare walked ground (nothing drawn would
    // cover the hole), nor beside them, nor where the terrain is under them,
    // nor where they're deep under it (meant to be buried).
    const std::vector<std::array<Vec3, 3>> step{{Vec3{10, -0.25f, 0}, Vec3{12, -0.25f, 0}, Vec3{10, -0.25f, 2}}};
    const std::array<Vec3, 3> porch_floor{Vec3{14, -0.25f, 0}, Vec3{15, -0.25f, 0}, Vec3{14, -0.25f, 1}};
    const std::array<Vec3, 3> bare{Vec3{18, -0.25f, 0}, Vec3{20, -0.25f, 0}, Vec3{18, -0.25f, 2}};
    const std::vector<std::array<Vec3, 3>> outside_walked{step[0], bare};
    const std::vector<std::array<Vec3, 3>> outside_drawn{step[0], porch_floor};
    const auto flat = [](double h) { return [h](double, double) { return h; }; };
    const auto street = room_terrain_holes(walked, drawn, flat(0.0), 0, outside_walked, outside_drawn);
    CHECK(street.at(10.375, 0.375) && cell(street, 10.375, 0.375) == 1);
    CHECK(cell(street, 14.375, 0.375) == 2 && !street.at(14.375, 0.375));
    CHECK(cell(street, 18.375, 0.375) == 0);  // walked, drawn nowhere: the street stays
    CHECK(cell(street, 11.875, 0.375) == 0);  // only a corner over the step: the street stays
    CHECK(cell(street, 9.875, 0.375) == 0);   // beside it
    const auto under = room_terrain_holes(walked, drawn, flat(-1.0), 0, outside_walked, outside_drawn);
    CHECK(cell(under, 10.375, 0.375) == 0 && cell(under, 14.375, 0.375) == 0);
    const auto hill = room_terrain_holes(walked, drawn, flat(3.0), 0, outside_walked, outside_drawn);
    CHECK(cell(hill, 10.375, 0.375) == 0 && cell(hill, 14.375, 0.375) == 0);
    // A steep outside floor (45 degrees: a cave's rock skirt), walked and
    // drawn, 0.25 m under a hillside as steep: the hillside stays (bug
    // report 156: a hole on a slope showed through the hill from below).
    const std::array<Vec3, 3> skirt{Vec3{10, 10, 0}, Vec3{12, 12, 0}, Vec3{10, 10, 2}};
    const auto slope = [](double x, double) { return x + 0.25; };
    CHECK(room_terrain_holes(walked, drawn, slope, 0, {skirt}, {skirt}).cells.size() ==
          room_terrain_holes(walked, drawn, slope, 0, {}, {}).cells.size());
    CHECK(room_terrain_holes({}, {}, slope, 0, {skirt}, {skirt}).empty());
    // Only the outside's, nothing else to cut: a patch all the same.
    const auto alone = room_terrain_holes({}, {}, flat(0.0), 0, step, step);
    CHECK(!alone.empty() && alone.at(10.375, 0.375));
    CHECK(room_terrain_holes({}, {}, flat(-1.0), 0, outside_walked, outside_drawn).empty());
    // A drawn ramp (x 30..32, 1 m up at z 0, 0.5 m under the street at z 5:
    // 17 degrees) whose walked floor is the street, at the ground over its
    // foot (z 3..6): the street stays over the foot (bug report 238: the
    // Lucky Despot's gangway, a pit in the street with its end at the
    // bottom). Walked down it, its foot's opened as before; and a flat porch
    // under the street's walked floor is still hidden.
    const std::vector<std::array<Vec3, 3>> gangway{{Vec3{30, 1, 0}, Vec3{32, 1, 0}, Vec3{30, -0.5f, 5}},
                                                   {Vec3{32, 1, 0}, Vec3{32, -0.5f, 5}, Vec3{30, -0.5f, 5}}};
    const std::vector<std::array<Vec3, 3>> sheet{{Vec3{13, 0, -1}, Vec3{33, 0, -1}, Vec3{13, 0, 6}},
                                                 {Vec3{33, 0, -1}, Vec3{33, 0, 6}, Vec3{13, 0, 6}}};
    const auto foot = room_terrain_holes({}, {}, flat(0.0), 0, sheet, gangway);
    CHECK(cell(foot, 31.125, 4.375) == 0);
    std::vector<std::array<Vec3, 3>> with_porch = gangway;
    with_porch.push_back(porch_floor);
    CHECK(cell(room_terrain_holes({}, {}, flat(0.0), 0, sheet, with_porch), 14.375, 0.375) == 2);
    const auto walked_down = room_terrain_holes({}, {}, flat(0.0), 0, gangway, gangway);
    CHECK(walked_down.at(31.125, 4.375));

    // The floors' rooms: a cellar reaching 4 m up (under the street at 5 m)
    // keeps the street over it, walked or drawn; so does one whose ceiling
    // is 4 m up though a lamp reaches 6 m; a room reaching over the street
    // (a ground floor's, 6 m up) is opened.
    const std::vector<int> first{0};
    const auto cellar = room_terrain_holes(walked, drawn, flat(5.0), site_room_depth, {}, {},
                                           {RoomShape{{}, 4.0}}, first, first);
    CHECK(!cellar.at(1.0, 0.5) && cell(cellar, 1.0, 0.5) == 0 && cell(cellar, 3.375, 0.375) == 0);
    const RoomShape lamp{{{Vec3{-10, 4, -10}, Vec3{10, 4, -10}, Vec3{-10, 4, 10}},
                          {Vec3{10, 4, -10}, Vec3{10, 4, 10}, Vec3{-10, 4, 10}}},
                         6.0};
    CHECK(room_ceiling_at(lamp, 1.0, 0.5, 0.0) == 4.0 && room_ceiling_at(lamp, 1.0, 0.5, 3.5) == 6.0);
    // A counter 1.5 m up under the ceiling: the ceiling's over it all the same.
    RoomShape counter = lamp;
    counter.roof.push_back({Vec3{0, 1.5f, 0}, Vec3{2, 1.5f, 0}, Vec3{0, 1.5f, 2}});
    CHECK(room_ceiling_at(counter, 0.5, 0.5, 0.0) == 4.0);
    const auto lit = room_terrain_holes(walked, drawn, flat(5.0), site_room_depth, {}, {}, {lamp}, first, first);
    CHECK(!lit.at(1.0, 0.5) && cell(lit, 3.375, 0.375) == 0);
    const auto ground_floor = room_terrain_holes(walked, drawn, flat(5.0), site_room_depth, {}, {},
                                                 {RoomShape{{}, 6.0}}, first, first);
    CHECK(ground_floor.at(1.0, 0.5) && cell(ground_floor, 3.375, 0.375) == 2);

    // A cave's floor carried over its drawn rock (admin report 379): a slope
    // x 5..7, from 0 to 1 m up, in a room reaching 3 m up. Terrain 0.8 m up
    // is a lid (there from above only) by cells' centers where it's over the
    // slope, not where the slope rises over it; terrain under it stays, as
    // does terrain over the room's top. A lid is no hole: at() is false.
    const std::vector<std::array<Vec3, 3>> carried{{Vec3{5, 0, 0}, Vec3{7, 1, 0}, Vec3{5, 0, 2}},
                                                   {Vec3{7, 1, 0}, Vec3{7, 1, 2}, Vec3{5, 0, 2}}};
    const std::vector<int> carried_room{0, 0};
    const std::vector<RoomShape> cave{RoomShape{{}, 3.0}};
    const auto rock = [&](double h) {
        return room_terrain_holes({}, {}, flat(h), site_room_depth, {}, {}, cave, {}, {}, false, carried, carried_room);
    };
    const auto at_foot = rock(0.8);
    CHECK(!at_foot.empty() && cell(at_foot, 5.375, 0.375) == core::TerrainHoles::lid_cell &&
          cell(at_foot, 6.125, 1.625) == core::TerrainHoles::lid_cell);
    CHECK(at_foot.lid_at(5.375, 0.375) && !at_foot.at(5.375, 0.375));
    CHECK(cell(at_foot, 6.875, 0.375) == 0);  // the slope 0.94 m up, over the terrain
    CHECK(cell(rock(-1.0), 5.375, 0.375) == 0);
    CHECK(cell(rock(5.0), 5.375, 0.375) == 0);  // over the room's top
    // A walked floor's hole stays a hole where the carried floor runs under it.
    const std::vector<std::array<Vec3, 3>> tunnel{{Vec3{4.5f, 0, 0}, Vec3{5.9f, 0, 0}, Vec3{4.5f, 0, 2}},
                                                  {Vec3{5.9f, 0, 0}, Vec3{5.9f, 0, 2}, Vec3{4.5f, 0, 2}}};
    const auto both = room_terrain_holes(tunnel, {}, flat(0.8), site_room_depth, {}, {}, cave, {0, 0}, {}, false,
                                         carried, carried_room);
    CHECK(both.at(5.375, 0.375) && cell(both, 6.375, 1.125) == core::TerrainHoles::lid_cell);
}

// An outside floor over rooms: a 10 x 10 m sheet at y 0, a stairwell's
// floor 1 m under its corner (x 0..2, z 0..2), a ground floor's 0.4 m over
// it (x 6..8), a cellar's 3 m under it. Where it lies over the stairwell it
// goes, nowhere else; over the higher floor, over the cellar (room to walk
// under it) and with no rooms, it stays whole.
void test_outside_floor_left() {
    const std::array<Vec3, 3> sheet{Vec3{0, 0, 0}, Vec3{10, 0, 0}, Vec3{0, 0, 10}};
    const auto square = [](float x0, float x1, float y) {
        return std::vector<std::array<Vec3, 3>>{{Vec3{x0, y, 0}, Vec3{x1, y, 0}, Vec3{x1, y, 2}},
                                                {Vec3{x0, y, 0}, Vec3{x1, y, 2}, Vec3{x0, y, 2}}};
    };
    const auto covers = [](const std::vector<std::array<Vec3, 3>>& pieces, double x, double z) {
        for (const auto& t : pieces) {
            const auto side = [&](Vec3 a, Vec3 b) { return (b.x - a.x) * (z - a.z) - (b.z - a.z) * (x - a.x); };
            const double a = side(t[0], t[1]), b = side(t[1], t[2]), c = side(t[2], t[0]);
            if ((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0)) return true;
        }
        return false;
    };
    CHECK(outside_floor_left(sheet, {}).size() == 1);
    CHECK(outside_floor_left(sheet, square(6, 8, 0.4f)).size() == 1);
    CHECK(outside_floor_left(sheet, square(0, 2, -3)).size() == 1);
    size_t dropped = 0;
    const auto left = outside_floor_left(sheet, square(0, 2, -1), &dropped);
    CHECK(dropped > 0 && left.size() > 1);
    CHECK(!covers(left, 1.0, 1.0) && !covers(left, 0.3, 1.7) && !covers(left, 1.7, 0.3));
    CHECK(covers(left, 3.0, 1.0) && covers(left, 1.0, 3.0) && covers(left, 6.0, 2.0) && covers(left, 2.0, 6.0));
    double area = 0;
    for (const auto& t : left) {
        area += std::abs((t[1].x - t[0].x) * (t[2].z - t[0].z) - (t[2].x - t[0].x) * (t[1].z - t[0].z)) / 2;
    }
    CHECK(area > 50 - 4 - 1 && area < 50 - 4 + 1);  // the sheet less the stairwell, give or take a piece's edge
}

// Bug report 180: a building's outside floor in the air. A 20 x 20 m sheet
// at y 0 over terrain level with it out to x 8, then falling 1 m a meter
// (Jabba's palace's floor past its flattened ground, over the dunes), with a
// drawn porch 0.2 m under the sheet at x 14..16, z 0..2. It stays over the
// level ground and on the porch, and goes over the slope; over level ground,
// buried, or a hand's breadth over the terrain, it stays whole.
void test_outside_floor_grounded() {
    const std::array<Vec3, 3> sheet{Vec3{0, 0, 0}, Vec3{20, 0, 0}, Vec3{0, 0, 20}};
    const std::vector<std::array<Vec3, 3>> porch{{Vec3{14, -0.2f, 0}, Vec3{16, -0.2f, 0}, Vec3{16, -0.2f, 2}},
                                                 {Vec3{14, -0.2f, 0}, Vec3{16, -0.2f, 2}, Vec3{14, -0.2f, 2}}};
    const auto covers = [](const std::vector<std::array<Vec3, 3>>& pieces, double x, double z) {
        for (const auto& t : pieces) {
            const auto side = [&](Vec3 a, Vec3 b) { return (b.x - a.x) * (z - a.z) - (b.z - a.z) * (x - a.x); };
            const double a = side(t[0], t[1]), b = side(t[1], t[2]), c = side(t[2], t[0]);
            if ((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0)) return true;
        }
        return false;
    };
    const auto level = [](double, double) { return 0.0; };
    CHECK(outside_floor_grounded(sheet, {}, level).size() == 1);
    CHECK(outside_floor_grounded(sheet, {}, [](double, double) { return 2.0; }).size() == 1);
    CHECK(outside_floor_grounded(sheet, {}, [](double, double) { return -0.2; }).size() == 1);
    const auto dunes = [](double x, double) { return x < 8 ? 0.0 : 8 - x; };
    size_t dropped = 0;
    const auto left = outside_floor_grounded(sheet, porch, dunes, &dropped);
    CHECK(dropped > 0 && left.size() > 1);
    CHECK(covers(left, 2, 2) && covers(left, 6, 10) && covers(left, 7.5, 1));
    CHECK(covers(left, 15, 1));  // on the porch
    CHECK(!covers(left, 12, 2) && !covers(left, 10, 8) && !covers(left, 18, 1) && !covers(left, 15, 3.5));
    size_t none = 0;
    CHECK(outside_floor_grounded(sheet, {}, dunes, &none).size() > 1 && none > 0);
    CHECK(!covers(outside_floor_grounded(sheet, {}, dunes), 15, 1));  // no porch: nothing holds it up there
}

// A particle effect: a fire's emitter, its waveforms in their places (the
// 7th its radius, 8th shape size, 9th spread, 10th rate, 11th speed, 15th
// lifetime, 16th gravity), its particle's colors, alpha, speed and size over
// its life, an effect each particle carries (PATT), and a 4 x 4 sprite
// sheet at 16 frames a second.
void test_particle_effect() {
    const auto wave = [](std::vector<std::array<float, 4>> points) {
        Bytes data(12, 0);
        data[0] = 1;
        data[8] = uint8_t(points.size());
        for (const auto& p : points) {
            const Bytes f = floats({p[0], p[1], p[2], p[3]});
            data.insert(data.end(), f.begin(), f.end());
        }
        return form("WVFM", {chunk("0001", data)});
    };
    const auto constant = [&](float value) { return wave({{0, value, 0, 0}, {1, value, 0, 0}}); };
    std::vector<Bytes> emitter{form("PTIM", {chunk("0001", Bytes(24, 0))})};
    for (int i = 1; i <= 16; ++i) {
        if (i == 8) {
            emitter.push_back(wave({{0, 0, 7, 0}, {1, 0, 7, 0}}));
        } else if (i == 9) {
            emitter.push_back(wave({{0, 0, 45, 0}, {1, 0, 45, 0}}));
        } else if (i == 15) {
            emitter.push_back(wave({{0, 1, 0, 0.5f}, {1, 1, 0, 0.5f}}));
        } else {
            const float values[17] = {0, 0, 0, 0, 0, 0, 0, 0.6f, 0, 0, 4, 0.1f, 0, 0, 0, 0, -0.14f};
            emitter.push_back(constant(values[i]));
        }
    }
    Bytes settings = text("fire");
    settings.resize(settings.size() + 20, 0);
    emitter.push_back(chunk("0000", settings));
    Bytes colors(12, 0);
    colors[8] = 2;
    for (const float f : {0.0f, 1.0f, 0.5f, 0.0f, 1.0f, 0.2f, 0.1f, 0.0f}) {
        const Bytes b = floats({f});
        colors.insert(colors.end(), b.begin(), b.end());
    }
    Bytes texture = text("shader\\fire.sht");
    for (const uint32_t u : {16u, 0u, 15u}) {
        texture.insert(texture.end(), {uint8_t(u), 0, 0, 0});
    }
    const Bytes sheet = floats({0.25f});
    texture.insert(texture.end(), sheet.begin(), sheet.end());
    texture.insert(texture.end(), {4, 0, 0, 0});
    const Bytes fps = floats({16});
    texture.insert(texture.end(), fps.begin(), fps.end());
    texture.push_back(1);
    emitter.push_back(form(
        "PTQD", {form("PTCL", {form("0002", {chunk("0000", text("fire")), form("CLRR", {chunk("0001", colors)}),
                                             wave({{0, 0, 0, 0}, {0.5f, 1, 0, 0}, {1, 0, 0, 0}}), constant(1),
                                             form("PATT", {form("0001", {chunk("0000", text("Appearance\\pt_ash.prt"))})})})}),
                 form("0001", {constant(0), constant(0.6f), constant(0.3f), form("PTEX", {chunk("0000", texture)})})}));
    const Bytes effect =
        form("PEFT", {form("0001", {form("PTIM", {chunk("0001", Bytes(24, 0))}), chunk("0000", {1, 0, 0, 0}),
                                    form("EMGP", {form("0001", {chunk("0000", {1, 0, 0, 0}),
                                                               form("EMTR", {form("0012", emitter)})})})})});

    const std::vector<ParticleEmitter> emitters = parse_particle_effect(effect);
    CHECK(emitters.size() == 1);
    if (emitters.empty()) {
        return;
    }
    const ParticleEmitter& e = emitters[0];
    CHECK(e.name == "fire" && e.rate.mean() == 4 && std::abs(e.speed.mean() - 0.1f) < 1e-6f);
    CHECK(e.lifetime.low() == 1 && e.lifetime.high() == 1.5f && std::abs(e.gravity.mean() + 0.14f) < 1e-6f);
    CHECK(std::abs(e.radius.mean() - 0.6f) < 1e-6f && e.spread.low() == -45 && e.spread.high() == 0);
    CHECK(e.color.size() == 2 && e.color[1][1] == 0.2f && e.alpha.points.size() == 3 && e.alpha.points[1].value == 1);
    CHECK(e.speed_scale.mean() == 1 && std::abs(e.size.mean() - 0.6f) < 1e-6f);
    CHECK(e.shader == "shader/fire.sht" && e.frames == 16 && e.grid == 4 && e.fps == 16);
    CHECK(e.shape_size.low() == -7 && e.shape_size.high() == 0);
    CHECK(e.attachments == std::vector<std::string>{"appearance/pt_ash.prt"});
    // An older emitter (0009: an entertainer's dazzle) reads the same, and a
    // mesh particle's (PTMH, a disco ball) is passed over.
    const Bytes older =
        form("PEFT", {form("0001", {form("EMGP", {form("0001", {form("EMTR", {form("0009", emitter)}),
                                                               form("EMTR", {form("0011", {form("PTMH", {})})})})})})});
    const std::vector<ParticleEmitter> old_emitters = parse_particle_effect(older);
    CHECK(old_emitters.size() == 1 && !old_emitters.empty() && old_emitters[0].rate.mean() == 4);
    bool threw = false;
    try {
        parse_particle_effect(form("XXXX", {}));
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

// A drawn mesh (glTF space given, stored as Galaxies keeps it: x mirrored).
StaticMesh drawn_mesh(const std::vector<std::array<Vec3, 3>>& triangles) {
    StaticMesh mesh;
    StaticMesh::Part part;
    for (const auto& t : triangles) {
        for (const Vec3& v : t) {
            part.indices.push_back(uint32_t(part.positions.size()));
            part.positions.push_back(to_gltf(v));
        }
    }
    mesh.parts.push_back(std::move(part));
    return mesh;
}

// An upright box's faces (drawn or solid), x0..x1 by z0..z1, y0..y1.
std::vector<std::array<Vec3, 3>> box(float x0, float x1, float y0, float y1, float z0, float z1) {
    const Vec3 c[8] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1},
                       {x0, y1, z0}, {x1, y1, z0}, {x1, y1, z1}, {x0, y1, z1}};
    const int faces[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
    std::vector<std::array<Vec3, 3>> out;
    for (const auto& f : faces) {
        out.push_back({c[f[0]], c[f[1]], c[f[2]]});
        out.push_back({c[f[0]], c[f[2]], c[f[3]]});
    }
    return out;
}

// An uncrossable floor edge's wall as add_floor_collision makes it: four
// triangles, both ways, `height` up.
void edge_wall(std::vector<std::array<Vec3, 3>>& walls, Vec3 p, Vec3 q, float height) {
    const Vec3 up{0, height, 0};
    walls.push_back({p, q, q + up});
    walls.push_back({p, q + up, p + up});
    walls.push_back({p, q + up, q});
    walls.push_back({p, p + up, q + up});
}

float top_of(const std::vector<std::array<Vec3, 3>>& triangles) {
    float top = -1e30f;
    for (const auto& t : triangles) {
        for (const Vec3& v : t) top = std::max(top, v.y);
    }
    return top;
}

// Bug reports 54 and 57: a shuttleport's floor-edge walls stood 3 m over a
// knee-high kerb, and over the open edge of its walkway.
void test_clip_walls_to_drawn() {
    // A 10 m floor at 0, a 0.4 m kerb along its z = 0 edge, a 3 m wall drawn
    // along its x = 10 edge, nothing over its z = 10 edge.
    std::vector<std::array<Vec3, 3>> drawn_tris = {{Vec3{0, 0, 0}, Vec3{10, 0, 10}, Vec3{10, 0, 0}},
                                                   {Vec3{0, 0, 0}, Vec3{0, 0, 10}, Vec3{10, 0, 10}}};
    for (const auto& t : box(0, 10, 0, 0.4f, -0.2f, 0.2f)) drawn_tris.push_back(t);
    for (const auto& t : box(9.8f, 10.2f, 0, 3, 0, 10)) drawn_tris.push_back(t);
    const DrawnPoints drawn(drawn_mesh(drawn_tris));
    CHECK(std::abs(drawn.top(5, 0, -1, 4) - 0.4f) < 0.01f);
    CHECK(drawn.top(5, 20, -1, 4) == -1);
    CHECK(drawn.near(Vec3{5, 0, 5}, 0.5f) && !drawn.near(Vec3{5, 2, 5}, 0.5f));

    std::vector<std::array<Vec3, 3>> walls;
    edge_wall(walls, {0, 0, 0}, {10, 0, 0}, 3);    // the kerb's
    edge_wall(walls, {10, 0, 0}, {10, 0, 10}, 3);  // the drawn wall's
    edge_wall(walls, {10, 0, 10}, {0, 0, 10}, 3);  // the open edge's
    walls.push_back({Vec3{20, 0, 0}, Vec3{21, 0, 0}, Vec3{21, 1, 0}});  // not an edge's: kept
    CHECK(clip_walls_to_drawn(walls, drawn) == 2);
    CHECK(walls.size() == 9);
    // The kerb's comes down to 0.4 m, the drawn wall's stays 3 m.
    std::vector<std::array<Vec3, 3>> kerb(walls.begin(), walls.begin() + 4);
    std::vector<std::array<Vec3, 3>> drawn_wall(walls.begin() + 4, walls.begin() + 8);
    CHECK(std::abs(top_of(kerb) - 0.4f) < 0.05f);
    CHECK(top_of(drawn_wall) == 3);
    CHECK(walls.back()[2].y == 1);
    // Nothing drawn at all: every edge wall goes.
    std::vector<std::array<Vec3, 3>> alone;
    edge_wall(alone, {0, 0, 0}, {10, 0, 0}, 3);
    CHECK(clip_walls_to_drawn(alone, DrawnPoints(StaticMesh{})) == 1 && alone.empty());
}

// Bug report 57: a solid box standing well over the block it bounds.
void test_clip_solids_to_drawn() {
    // Drawn: a block 1 m high (0..2 by 0..2) and a post 3 m high (5..5.4).
    std::vector<std::array<Vec3, 3>> drawn_tris = box(0, 2, 0, 1, 0, 2);
    for (const auto& t : box(5, 5.4f, 0, 3, 0, 0.4f)) drawn_tris.push_back(t);
    const DrawnPoints drawn(drawn_mesh(drawn_tris));

    std::vector<std::array<Vec3, 3>> solids = box(0, 2, 0, 3.5f, 0, 2);  // 2.5 m over the block
    for (const auto& t : box(5, 5.4f, 0, 3, 0, 0.4f)) solids.push_back(t);  // the post's own
    for (const auto& t : box(10, 12, 0, 3, 10, 12)) solids.push_back(t);   // over nothing
    // A lone upright face (no footprint), over nothing: left as it is.
    solids.push_back({Vec3{20, 0, 0}, Vec3{22, 0, 0}, Vec3{22, 3, 0}});
    CHECK(clip_solids_to_drawn(solids, drawn) == 2);
    CHECK(solids.size() == 12 + 12 + 1);
    const std::vector<std::array<Vec3, 3>> block(solids.begin(), solids.begin() + 12);
    const std::vector<std::array<Vec3, 3>> post(solids.begin() + 12, solids.begin() + 24);
    CHECK(std::abs(top_of(block) - 1) < 0.01f);
    CHECK(top_of(post) == 3);
    CHECK(solids.back()[2].y == 3);
}

// The height of the highest of `triangles` over (x, z); -1e30 if none.
float top_at(const std::vector<std::array<Vec3, 3>>& triangles, float x, float z) {
    float best = -1e30f;
    for (const auto& [a, b, c] : triangles) {
        const float d = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
        if (std::abs(d) < 1e-6f) continue;
        const float u = ((x - a.x) * (c.z - a.z) - (c.x - a.x) * (z - a.z)) / d;
        const float v = ((b.x - a.x) * (z - a.z) - (x - a.x) * (b.z - a.z)) / d;
        if (u >= -1e-4f && v >= -1e-4f && u + v <= 1 + 1e-4f) {
            best = std::max(best, a.y + u * (b.y - a.y) + v * (c.y - a.y));
        }
    }
    return best;
}

// Bug report 143: a Lucky Despot engine's cylinder ran full width to the
// end of an engine tapering to a point; placed tilted, its rim was a ledge
// in the air in Mos Eisley. Solids reaching past what's drawn inside them
// sideways or aslant (not only over it) are cut back to it.
void test_trim_solids_to_drawn() {
    // Drawn: a slab 1 m thick along the x = 0 side of a 4 m box, and a wedge
    // in another 4 m box, its top sloping from 4 m (x = 10) to 0 (x = 14).
    std::vector<std::array<Vec3, 3>> drawn_tris = box(0, 1, 0, 4, 0, 4);
    const Vec3 w[6] = {{10, 0, 0}, {14, 0, 0}, {10, 4, 0}, {10, 0, 4}, {14, 0, 4}, {10, 4, 4}};
    const std::array<Vec3, 3> wedge[8] = {{w[0], w[2], w[1]}, {w[3], w[4], w[5]}, {w[0], w[1], w[4]},
                                          {w[0], w[4], w[3]}, {w[0], w[3], w[5]}, {w[0], w[5], w[2]},
                                          {w[1], w[2], w[5]}, {w[1], w[5], w[4]}};
    for (const auto& t : wedge) drawn_tris.push_back(t);
    const DrawnPoints drawn(drawn_mesh(drawn_tris));

    std::vector<std::array<Vec3, 3>> solids = box(0, 4, 0, 4, 0, 4);
    for (const auto& t : box(10, 14, 0, 4, 0, 4)) solids.push_back(t);
    CHECK(clip_solids_to_drawn(solids, drawn) == 2);
    std::vector<std::array<Vec3, 3>> slab, slope;
    for (const auto& t : solids) (t[0].x < 7 ? slab : slope).push_back(t);
    float slab_x = -1e30f;
    for (const auto& t : slab) {
        for (const Vec3& v : t) slab_x = std::max(slab_x, v.x);
    }
    CHECK(std::abs(slab_x - 1) < 0.05f);  // was 4
    CHECK(std::abs(top_of(slab) - 4) < 0.05f);
    CHECK(top_at(slab, 3, 2) < -1e29f);  // nothing left over x = 3
    for (const float x : {10.5f, 12.0f, 13.5f}) {
        CHECK(std::abs(top_at(slope, x, 2) - (14 - x)) < 0.05f);  // was 4 everywhere
    }

    // A solid as drawn, or not convex (an L of two boxes): left as it is.
    std::vector<std::array<Vec3, 3>> same = box(0, 1, 0, 4, 0, 4);
    CHECK(clip_solids_to_drawn(same, drawn) == 0 && same.size() == 12);
    std::vector<std::array<Vec3, 3>> ell = box(10, 14, 0, 4, 0, 1);
    for (const auto& t : box(10, 11, 0, 4, 1, 4)) ell.push_back(t);
    const size_t ell_size = ell.size();
    clip_solids_to_drawn(ell, drawn);
    CHECK(ell.size() == ell_size);
}

// The far ends of `triangles` along x and z, and their lowest y.
struct Extent {
    float x = -1e30f, z = -1e30f, low = 1e30f;
};
Extent extent_of(const std::vector<std::array<Vec3, 3>>& triangles) {
    Extent e;
    for (const auto& t : triangles) {
        for (const Vec3& v : t) {
            e.x = std::max(e.x, std::abs(v.x));
            e.z = std::max(e.z, std::abs(v.z));
            e.low = std::min(e.low, v.y);
        }
    }
    return e;
}

// Bug report 143's trim, follow-up: Galaxies draws pillars and walls as open
// shells (nothing under the ground, nothing at a wall's ends where the next
// meets it), with their boxes set just inside. Only the shell's top crossed
// the box, so the box was cut to a sheet there: Coronet's arches' pillars
// kept a sliver at their tops and nothing below. What's inside the drawn
// shell is drawn, and keeps its collision.
void test_trim_keeps_enclosed() {
    // box()'s triangles: bottom 0-1, top 2-3, sides z0 4-5, x1 6-7, z1 8-9, x0 10-11.
    const auto faces_of = [](const std::vector<std::array<Vec3, 3>>& all, std::initializer_list<int> keep) {
        std::vector<std::array<Vec3, 3>> out;
        for (const int i : keep) out.push_back(all[size_t(i)]);
        return out;
    };
    // A pillar 2 m square, 5 m high from 1 m underground, no bottom; its box
    // 1.6 by 1 m, reaching 0.2 m over its top.
    const DrawnPoints pillar(drawn_mesh(faces_of(box(-1, 1, -1, 5, -1, 1), {2, 3, 4, 5, 6, 7, 8, 9, 10, 11})));
    std::vector<std::array<Vec3, 3>> solid = box(-0.8f, 0.8f, -1, 5.2f, -0.5f, 0.5f);
    clip_solids_to_drawn(solid, pillar);
    const Extent kept = extent_of(solid);
    CHECK(kept.low <= 0);  // all of it over the ground (was a sheet at 5 m)
    CHECK(kept.x >= 0.79f && kept.z >= 0.49f);
    CHECK(std::abs(top_at(solid, 0, 0) - 5.2f) < 0.05f);

    // A wall 16 m long, its sides and top only; its box 0.8 m thick.
    const DrawnPoints wall(drawn_mesh(faces_of(box(-8, 8, -1, 4, -0.5f, 0.5f), {2, 3, 4, 5, 8, 9})));
    std::vector<std::array<Vec3, 3>> wall_solid = box(-8, 8, -1, 4.2f, -0.4f, 0.4f);
    clip_solids_to_drawn(wall_solid, wall);
    const Extent wall_kept = extent_of(wall_solid);
    CHECK(wall_kept.low <= 0 && wall_kept.x >= 7.99f && wall_kept.z >= 0.39f);
    for (const float x : {-7.0f, 0.0f, 7.0f}) {
        CHECK(std::abs(top_at(wall_solid, x, 0) - 4.2f) < 0.05f);
    }
}

// Bug report 175: a Mos Eisley house's outside has no collision of its own,
// only its outside floor's edge walls 3 m high, so a rocket jump went over
// them and through its roof. Its outside as drawn, from shell_least up:
// a house 10 m square and 6 m high. Its roof is ground (facing up, at 6 m),
// its walls reach from 2.5 m to 6 m facing out, and nothing under 2.5 m
// collides (the doorways, the porch). An awning 3 m up: its top is ground,
// its underside left out. Facing out comes from the drawn normals when there
// are any, whichever way a face is wound.
void test_building_shell() {
    const std::vector<std::array<Vec3, 3>> house = box(-5, 5, 0, 6, -5, 5);
    const auto normal = [](const std::array<Vec3, 3>& t) { return cross(t[1] - t[0], t[2] - t[0]); };
    // Walls out from (cx, cz) and over shell_least, their area; roofs facing up, at `top`.
    const auto check = [&](const BuildingShell& shell, float cx, float cz, float top, size_t roofs, double area) {
        double wall_area = 0;
        bool walls_out = true, walls_over = true, roofs_up = true;
        for (const auto& t : shell.walls) {
            const Vec3 n = normal(t);
            const Vec3 middle = (t[0] + t[1] + t[2]) * (1.0f / 3);
            walls_over = walls_over && std::min({t[0].y, t[1].y, t[2].y}) >= shell_least - 1e-4;
            walls_out = walls_out && n.x * (middle.x - cx) + n.z * (middle.z - cz) > 0;
            wall_area += length(n) / 2;
        }
        for (const auto& t : shell.roofs) {
            const Vec3 n = normal(t);
            roofs_up = roofs_up && n.y > 0.99f * length(n) && std::abs(t[0].y - top) < 1e-4f &&
                       std::abs(t[1].y - top) < 1e-4f && std::abs(t[2].y - top) < 1e-4f;
        }
        CHECK(walls_out && walls_over && roofs_up);
        CHECK(shell.roofs.size() == roofs);  // no floor under it, no underside
        CHECK(std::abs(wall_area - area) < 0.01);
    };
    // As Galaxies winds a drawn face, no normals: the four sides from 2.5 to 6 m.
    check(building_shell(drawn_mesh(house)), 0, 0, 6, 2, 4 * 10 * 3.5);
    // The awning, 2 by 4 m and 0.2 m thick, 3 m up: its top, and its four edges.
    check(building_shell(drawn_mesh(box(5, 7, 3, 3.2f, -2, 2))), 6, 0, 3.2f, 2, 2 * (2 + 4) * 0.2);
    // Wound the other way, with normals out: the normals win.
    StaticMesh normals;
    StaticMesh::Part& part = normals.parts.emplace_back();
    for (const auto& t : house) {
        const Vec3 out = normal(t) * -1.0f;  // box() winds its faces in
        for (const Vec3& v : {t[0], t[2], t[1]}) {
            part.indices.push_back(uint32_t(part.positions.size()));
            part.positions.push_back(to_gltf(v));
            part.normals.push_back(to_gltf(out * (1 / length(out))));
        }
    }
    check(building_shell(normals), 0, 0, 6, 2, 4 * 10 * 3.5);
    // All of it under shell_least: nothing.
    const BuildingShell low = building_shell(drawn_mesh(box(-5, 5, 0, 2.4f, -5, 5)));
    CHECK(low.roofs.empty() && low.walls.empty());
}

// Admin report 287: a model's outside floor (a filler building's yard) is
// held up over the terrain by its own drawn floors, as a building's is by
// its drawn outside. model_drawn_floors: a box's top and bottom (either way
// up, whatever its vertices' normals say), never its sides. Then a 20 x 20 m yard at y 0 over terrain level out to x 8 and
// falling 1 m a meter, the model a deck 2 m square whose top is at 0 at
// x 14..16, z 0..2: the yard stays over the level ground and on the deck,
// and goes over the open slope (12, 2), where it was an edge nobody saw.
void test_model_drawn_floors() {
    const auto deck = box(14, 16, -0.3f, 0, 0, 2);
    const auto drawn = model_drawn_floors(drawn_mesh(deck));
    CHECK(drawn.size() == 4);  // top and bottom, two triangles each
    for (const auto& t : drawn) {
        CHECK(std::abs(t[0].y - t[1].y) < 1e-5f && std::abs(t[1].y - t[2].y) < 1e-5f);
    }
    StaticMesh normals;
    StaticMesh::Part& part = normals.parts.emplace_back();
    for (const auto& t : deck) {
        const Vec3 out = cross(t[1] - t[0], t[2] - t[0]) * -1.0f;  // box() winds its faces in
        for (const Vec3& v : {t[0], t[2], t[1]}) {
            part.indices.push_back(uint32_t(part.positions.size()));
            part.positions.push_back(to_gltf(v));
            part.normals.push_back(to_gltf(out * (1 / length(out))));
        }
    }
    CHECK(model_drawn_floors(normals).size() == 4);
    // The Sarlacc pit's rim: a floor at 0 whose only drawn quad lies 30 m
    // under it draws none of it; the deck at the yard's height does.
    const std::vector<std::array<Vec3, 3>> rim{{Vec3{0, 0, 0}, Vec3{20, 0, 0}, Vec3{0, 0, 20}}};
    CHECK(!draws_any_floor(model_drawn_floors(drawn_mesh(box(0, 10, -30.2f, -30, 0, 10))), rim));
    CHECK(draws_any_floor(drawn, rim));
    const std::array<Vec3, 3> yard{Vec3{0, 0, 0}, Vec3{20, 0, 0}, Vec3{0, 0, 20}};
    const auto covers = [](const std::vector<std::array<Vec3, 3>>& pieces, double x, double z) {
        for (const auto& t : pieces) {
            const auto side = [&](Vec3 a, Vec3 b) { return (b.x - a.x) * (z - a.z) - (b.z - a.z) * (x - a.x); };
            const double a = side(t[0], t[1]), b = side(t[1], t[2]), c = side(t[2], t[0]);
            if ((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0)) return true;
        }
        return false;
    };
    const auto slope = [](double x, double) { return x < 8 ? 0.0 : 8 - x; };
    const auto left = outside_floor_grounded(yard, drawn, slope);
    CHECK(covers(left, 2, 2) && covers(left, 15, 1));
    CHECK(!covers(left, 12, 2) && !covers(left, 18, 1));
}

// A box whose top is `lean` m in from its bottom on every side (an adobe
// building's sloped walls), wound as box() winds.
std::vector<std::array<Vec3, 3>> frustum(float x0, float x1, float y0, float y1, float z0, float z1, float lean) {
    const Vec3 c[8] = {{x0, y0, z0},        {x1, y0, z0},        {x1, y0, z1},        {x0, y0, z1},
                       {x0 + lean, y1, z0 + lean}, {x1 - lean, y1, z0 + lean}, {x1 - lean, y1, z1 - lean},
                       {x0 + lean, y1, z1 - lean}};
    const int faces[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
    std::vector<std::array<Vec3, 3>> out;
    for (const auto& f : faces) {
        out.push_back({c[f[0]], c[f[1]], c[f[2]]});
        out.push_back({c[f[0]], c[f[2]], c[f[3]]});
    }
    return out;
}

// How far along the ray from o (unit d) it first meets one of `triangles`,
// either side; -1 if it doesn't within `reach`.
float first_hit(const std::vector<std::array<Vec3, 3>>& triangles, Vec3 o, Vec3 d, float reach = 100) {
    float best = -1;
    for (const auto& t : triangles) {
        const Vec3 e1 = t[1] - t[0], e2 = t[2] - t[0];
        const Vec3 p = cross(d, e2);
        const float det = dot(e1, p);
        if (std::abs(det) < 1e-12f) continue;
        const Vec3 s = o - t[0];
        const float u = dot(s, p) / det;
        const Vec3 q = cross(s, e1);
        const float v = dot(d, q) / det;
        const float along = dot(e2, q) / det;
        if (u >= -1e-5f && v >= -1e-5f && u + v <= 1 + 1e-5f && along > 0 && along <= reach &&
            (best < 0 || along < best)) {
            best = along;
        }
    }
    return best;
}

// Admin report 282: at the Darklighter cave's first tunnel a floor-edge
// wall stood 0.3 to 0.5 m in front of the cave's drawn rock, which rose
// away from the floor at 48 degrees. Its pieces went for that rock, put in
// in their place, and their back panels faced out over it; but core::World
// stands a body on anything up to 55 degrees, so a player walked up the
// rock past the edge and the panels shut him in. A wall's piece goes only
// for drawn faces steeper than that (drawn_fit_wall_slope), and none
// gentler is put in for one.
void test_fit_wall_gentle_rock() {
    // Drawn rock 4 m along x, rising from z = 0 at the floor's height away
    // from it (+z), `run` m back over 3 m up; the edge wall 0.1 m out, 3 m high.
    const auto rock = [](float run) {
        const Vec3 a{0, 0, 0}, b{4, 0, 0}, c{4, 3, run}, d{0, 3, run};
        return std::vector<std::array<Vec3, 3>>{{a, c, d}, {a, b, c}};  // (wound as Galaxies: clockwise)
    };
    // 48 degrees (Darklighter's): walkable to core::World, so the wall stays.
    std::vector<std::array<Vec3, 3>> gentle_walls, gentle_added, gentle_backs;
    edge_wall(gentle_walls, {0, 0, -0.1f}, {4, 0, -0.1f}, 3);
    const std::vector<std::array<Vec3, 3>> before = gentle_walls;
    const DrawnFit gentle = fit_to_drawn(gentle_added, gentle_walls, drawn_mesh(rock(2.7f)), 1e30, &gentle_backs);
    CHECK(gentle.wall_pieces == 0 && gentle.drawn == 0);
    CHECK(gentle_added.empty() && gentle_backs.empty());
    CHECK(gentle_walls.size() == before.size());
    // 70 degrees: a wall to core::World, so the pieces go for it, as before.
    std::vector<std::array<Vec3, 3>> steep_walls, steep_added, steep_backs;
    edge_wall(steep_walls, {0, 0, -0.1f}, {4, 0, -0.1f}, 3);
    const DrawnFit steep = fit_to_drawn(steep_added, steep_walls, drawn_mesh(rock(1.09f)), 1e30, &steep_backs);
    CHECK(steep.wall_pieces > 0 && steep.drawn > 0 && !steep_backs.empty());
    // Every face put in for them stops a body (steeper than 55 degrees).
    const float wall_y = float(std::cos(drawn_fit_wall_slope * std::numbers::pi / 180));
    for (const auto& t : steep_added) {
        const Vec3 n = cross(t[1] - t[0], t[2] - t[0]);
        CHECK(std::abs(n.y) / length(n) < wall_y);
    }
}

// Bug report 214: on Mos Eisley's adobe buildings (thm_tato_imprv_building_s03)
// the shots went into the drawn walls, as the building's own collision mesh
// lay up to 6 cm inside them, and in front of the walls' feet its yard's
// floor-edge walls stood upright 26 to 48 cm out, so scorch marks and bodies
// hung in the air there. Its collision put on what's drawn: a shot from any
// side, at any height, stops at the drawn wall, within 2 cm, and nothing gets
// through.
void test_fit_to_drawn() {
    // Drawn: 10 m square at its foot, 8 m high, its walls leaning in 0.4 m.
    const std::vector<std::array<Vec3, 3>> house = frustum(-5, 5, 0, 8, -5, 5, 0.4f);
    const StaticMesh drawn = drawn_mesh(house);
    // Its collision mesh 6 cm inside at its foot, on the walls at the top
    // (Galaxies' didn't follow the slope); its yard 0.3 m out round it, the
    // yard's edges walls 2.5 m high.
    std::vector<std::array<Vec3, 3>> solids = frustum(-4.94f, 4.94f, 0, 8, -4.94f, 4.94f, 0.34f);
    std::vector<std::array<Vec3, 3>> walls;
    const Vec3 yard[4] = {{-5.3f, 0, -5.3f}, {5.3f, 0, -5.3f}, {5.3f, 0, 5.3f}, {-5.3f, 0, 5.3f}};
    for (int k = 0; k < 4; ++k) edge_wall(walls, yard[k], yard[(k + 1) % 4], 2.5f);
    const std::vector<std::array<Vec3, 3>> inside_solids = solids;
    const DrawnFit fit = fit_to_drawn(solids, walls, drawn);
    // Its own collision, inside what's drawn, stays, the drawn walls in front added.
    CHECK(fit.solid_pieces == 0 && fit.wall_pieces > 0 && fit.drawn > 0);
    CHECK(solids.size() > inside_solids.size());
    for (size_t i = 0; i < inside_solids.size(); ++i) {
        for (size_t k = 0; k < 3; ++k) CHECK(length(solids[i][k] - inside_solids[i][k]) == 0);
    }
    CHECK(walls.empty());  // every piece of the yard's walls went: the drawn wall is 0.3 to 0.6 m behind
    // Shots level at it, from 20 m out, every way and height: they stop on
    // the drawn wall.
    const auto shots_stop_on = [&](const std::vector<std::array<Vec3, 3>>& all) {
        float worst = 0;
        int through = 0;
        for (int a = 0; a < 16; ++a) {
            const float yaw = float(a) * 0.3927f + 0.05f;
            const Vec3 d{std::sin(yaw), 0, std::cos(yaw)};
            for (const float h : {0.2f, 0.9f, 1.7f, 2.4f, 3.5f, 5.0f, 7.5f}) {
                for (const float side : {-2.0f, 0.0f, 2.0f}) {
                    const Vec3 o = Vec3{d.z * side, h, -d.x * side} - d * 20.0f;
                    const float stop = first_hit(all, o, d), seen = first_hit(house, o, d);
                    if (seen < 0) continue;
                    if (stop < 0 || stop > seen + 0.5f) {
                        ++through;
                    } else {
                        worst = std::max(worst, std::abs(stop - seen));
                    }
                }
            }
        }
        return through == 0 && worst <= drawn_fit_tolerance + 1e-3;
    };
    std::vector<std::array<Vec3, 3>> all = solids;
    all.insert(all.end(), walls.begin(), walls.end());
    CHECK(shots_stop_on(all));
    // And from above: its roof.
    CHECK(std::abs(first_hit(all, Vec3{1, 20, 1}, Vec3{0, -1, 0}) - 12) < 0.03f);

    // Its collision an upright box on its foot instead, so up to 0.4 m in
    // front of the leaning walls higher up: the box's sides go, the drawn
    // walls in their place.
    std::vector<std::array<Vec3, 3>> upright = box(-5, 5, 0, 8, -5, 5);
    std::vector<std::array<Vec3, 3>> no_yard;
    const DrawnFit proud = fit_to_drawn(upright, no_yard, drawn);
    CHECK(proud.solid_pieces > 0 && proud.drawn > 0);
    CHECK(shots_stop_on(upright));

    // A wall at the edge, as drawn (within 2 cm), stays as it was; one with
    // nothing drawn behind it (a walkway's open edge) or a drawn wall too far
    // behind (2 m), likewise.
    std::vector<std::array<Vec3, 3>> slab = box(0, 4, 0, 3, 0, 1);  // drawn x 0..4, z 0..1, 3 m high
    std::vector<std::array<Vec3, 3>> edges, none;
    edge_wall(edges, {0, 0, -0.01f}, {4, 0, -0.01f}, 3);  // on its z = 0 face
    edge_wall(edges, {0, 0, 3.0f}, {4, 0, 3.0f}, 3);      // 2 m off its z = 1 face
    edge_wall(edges, {10, 0, 0}, {14, 0, 0}, 3);          // nothing drawn near
    const std::vector<std::array<Vec3, 3>> before = edges;
    const DrawnFit stays = fit_to_drawn(none, edges, drawn_mesh(slab));
    CHECK(stays.wall_pieces == 0 && stays.drawn == 0 && none.empty());
    bool unchanged = edges.size() == before.size();
    for (size_t i = 0; unchanged && i < edges.size(); ++i) {
        for (size_t k = 0; k < 3; ++k) {
            unchanged = unchanged && length(edges[i][k] - before[i][k]) == 0;
        }
    }
    CHECK(unchanged);

    // A wall's piece that went is put back on the drawn face both ways (it
    // stopped bodies from either side); with `under`, only under that height.
    std::vector<std::array<Vec3, 3>> one;
    edge_wall(one, {0, 0, -0.3f}, {4, 0, -0.3f}, 3);  // 0.3 m in front of the z = 0 face, as high
    std::vector<std::array<Vec3, 3>> added;
    const DrawnFit moved = fit_to_drawn(added, one, drawn_mesh(slab), 2.5);
    CHECK(one.empty() && moved.drawn > 0);
    int facing_out = 0, facing_in = 0;
    float top = -1e30f;
    for (const auto& t : added) {
        const Vec3 n = cross(t[1] - t[0], t[2] - t[0]);
        for (const Vec3& v : t) {
            CHECK(std::abs(v.z) < 1e-4f);  // on the drawn face, z = 0
            top = std::max(top, v.y);
        }
        (n.z < 0 ? facing_out : facing_in) += 1;
    }
    CHECK(facing_out > 0 && facing_out == facing_in);
    CHECK(std::abs(top - 2.5f) < 1e-4f);  // the face is 3 m high, cut at 2.5
    // With `backs`: the drawn face one way (out, where the wall's foot was),
    // and the piece itself where it stood, facing the drawn face, 2 m high.
    std::vector<std::array<Vec3, 3>> one_more, added_once, backs;
    edge_wall(one_more, {0, 0, -0.3f}, {4, 0, -0.3f}, 2);
    const DrawnFit backed = fit_to_drawn(added_once, one_more, drawn_mesh(slab), 2.5, &backs);
    CHECK(one_more.empty() && backed.drawn > 0 && added_once.size() == size_t(backed.drawn));
    for (const auto& t : added_once) CHECK(cross(t[1] - t[0], t[2] - t[0]).z < 0);
    CHECK(backs.size() == 2);  // its columns alike: one panel
    double back_area = 0;
    for (const auto& t : backs) {
        const Vec3 n = cross(t[1] - t[0], t[2] - t[0]);
        CHECK(n.z > 0);  // facing the drawn face (+z of it)
        back_area += length(n) / 2;
        for (const Vec3& v : t) CHECK(std::abs(v.z + 0.3f) < 1e-4f && v.y <= 2 + 1e-4f);
    }
    CHECK(std::abs(back_area - 8) < 1e-3);  // 4 m long, 2 m high
    // With the floor's side known (the room at -z), the panel faces away from
    // the room and never stands between it and the drawn face (core::World
    // would read the room as inside something): the wall stood in front of
    // the drawn face, so the panel stands just behind the drawn face.
    for (const float wall_z : {-0.3f}) {
        std::vector<std::array<Vec3, 3>> room_wall, room_added, room_backs;
        edge_wall(room_wall, {0, 0, wall_z}, {4, 0, wall_z}, 2);
        const std::vector<std::array<Vec3, 3>> room_floor{{Vec3{0, 0, wall_z}, Vec3{4, 0, wall_z}, Vec3{4, 0, -3}},
                                                         {Vec3{0, 0, wall_z}, Vec3{4, 0, -3}, Vec3{0, 0, -3}}};
        fit_to_drawn(room_added, room_wall, drawn_mesh(slab), 1e30, &room_backs, &room_floor);
        CHECK(room_wall.empty() && !room_backs.empty());
        const float expect_z = 0.02f;
        for (const auto& t : room_backs) {
            CHECK(cross(t[1] - t[0], t[2] - t[0]).z > 0);  // facing away from the room
            for (const Vec3& v : t) CHECK(std::abs(v.z - expect_z) < 1e-3f);
        }
        // From the room, straight at the wall: the drawn face comes first.
        for (const auto& t : room_added) {
            for (const Vec3& v : t) CHECK(v.z < 1e-4f);
        }
    }
    // A doorway: walls either side of a gap on a floor's edge, in front of
    // one big drawn face over it all (a tent's front over its door). The face
    // goes in either side and over the door, not in it, a body's height and
    // more: no doorway shuts that was open.
    std::vector<std::array<Vec3, 3>> door_walls, door_added, door_backs;
    edge_wall(door_walls, {0, 0, -0.3f}, {1.5f, 0, -0.3f}, 3);
    edge_wall(door_walls, {2.5f, 0, -0.3f}, {4, 0, -0.3f}, 3);
    const std::vector<std::array<Vec3, 3>> door_floor{{Vec3{0, 0, 0.5f}, Vec3{4, 0, 0.5f}, Vec3{4, 0, -3}},
                                                     {Vec3{0, 0, 0.5f}, Vec3{4, 0, -3}, Vec3{0, 0, -3}}};
    const DrawnFit door = fit_to_drawn(door_added, door_walls, drawn_mesh(slab), 1e30, &door_backs, &door_floor);
    CHECK(door_walls.empty() && door.drawn > 0 && door.doorways > 0);
    bool left = false, right = false, over_door = false, in_door = false;
    for (const auto& t : door_added) {
        const Vec3 m = (t[0] + t[1] + t[2]) * (1.0f / 3);
        left = left || m.x < 1.2f;
        right = right || m.x > 2.8f;
        const bool gap = m.x > 1.55f && m.x < 2.45f;
        over_door = over_door || (gap && m.y > float(drawn_fit_doorway));
        in_door = in_door || (gap && m.y < float(drawn_fit_doorway) - 0.05f);
    }
    CHECK(left && right && over_door && !in_door);
    // Without the floor, as before: the face whole, over the door too.
    std::vector<std::array<Vec3, 3>> shut_walls, shut_added;
    edge_wall(shut_walls, {0, 0, -0.3f}, {1.5f, 0, -0.3f}, 3);
    edge_wall(shut_walls, {2.5f, 0, -0.3f}, {4, 0, -0.3f}, 3);
    fit_to_drawn(shut_added, shut_walls, drawn_mesh(slab), 1e30, &door_backs);
    CHECK(shut_added.size() == 2);

    // A drawn wall in hand-sized triangles (10 cm: 2,400 of them) goes in
    // as a few big ones, still on it: shots stop on it, nothing through.
    std::vector<std::array<Vec3, 3>> fine;
    for (int i = 0; i < 40; ++i) {
        for (int j = 0; j < 30; ++j) {
            const float x0 = 0.1f * float(i), x1 = x0 + 0.1f, y0 = 0.1f * float(j), y1 = y0 + 0.1f;
            fine.push_back({Vec3{x0, y0, 0}, Vec3{x1, y0, 0}, Vec3{x1, y1, 0}});  // (as box()'s z = 0 face is wound)
            fine.push_back({Vec3{x0, y0, 0}, Vec3{x1, y1, 0}, Vec3{x0, y1, 0}});
        }
    }
    for (const auto& t : box(0, 4, 0, 3, 0.05f, 1)) fine.push_back(t);  // (closed behind: a slab)
    std::vector<std::array<Vec3, 3>> fine_wall, fine_added, fine_backs;
    edge_wall(fine_wall, {0, 0, -0.3f}, {4, 0, -0.3f}, 2);
    const DrawnFit simple = fit_to_drawn(fine_added, fine_wall, drawn_mesh(fine), 1e30, &fine_backs);
    CHECK(fine_wall.empty() && simple.drawn > 0 && simple.drawn < 40);
    for (const auto& t : fine_added) {
        for (const Vec3& v : t) CHECK(std::abs(v.z) < 1e-4f);
    }
    int stopped = 0, missed = 0;
    for (int i = 0; i < 39; ++i) {
        for (int j = 0; j < 19; ++j) {
            const float d = first_hit(fine_added, Vec3{0.05f + 0.1f * float(i) + 0.013f, 0.05f + 0.1f * float(j), -5},
                                      Vec3{0, 0, 1});
            (d > 0 && std::abs(d - 5) < 1e-3f ? stopped : missed) += 1;
        }
    }
    CHECK(stopped > 0 && missed == 0);

    // A curved drawn wall (a cylinder 3 m round, drawn in 2-degree strips 20 cm
    // high) behind a box face standing up to 0.3 m off it: fewer triangles,
    // and none more than drawn_fit_simplify off the drawn curve.
    std::vector<std::array<Vec3, 3>> curve;
    constexpr float radius = 3, step_angle = 2 * 3.14159265f / 180;
    for (int i = 0; i < 20; ++i) {
        const float a0 = -0.35f + step_angle * float(i), a1 = a0 + step_angle;
        for (int j = 0; j < 10; ++j) {
            const float y0 = 0.2f * float(j), y1 = y0 + 0.2f;
            const Vec3 p0{radius * std::sin(a0), y0, radius * std::cos(a0) - radius};
            const Vec3 p1{radius * std::sin(a1), y0, radius * std::cos(a1) - radius};
            const Vec3 up{0, y1 - y0, 0};
            curve.push_back({p0, p1, p1 + up});  // facing +z (out of the cylinder), as drawn
            curve.push_back({p0, p1 + up, p0 + up});
        }
    }
    // (Drawn faces facing out of the cylinder: drawn_mesh's are turned, so wound in.)
    for (auto& t : curve) std::swap(t[1], t[2]);
    const float x_lo = radius * std::sin(-0.35f), x_hi = radius * std::sin(-0.35f + 20 * step_angle);
    // The rest of it drawn as a block behind the curve, the box's other
    // faces on it.
    for (const auto& t : box(x_lo - 0.2f, x_hi + 0.2f, 0, 2, -1.5f, -0.25f)) curve.push_back(t);
    std::vector<std::array<Vec3, 3>> slab_box = box(x_lo - 0.2f, x_hi + 0.2f, 0, 2, -1.51f, 0.02f);
    std::vector<std::array<Vec3, 3>> curve_walls;
    const DrawnFit curved = fit_to_drawn(slab_box, curve_walls, drawn_mesh(curve));
    CHECK(curved.solid_pieces > 0 && curved.drawn > 0 && size_t(curved.drawn) < 400 / 2);  // (the curve: 400)
    float off_curve = 0;
    for (const auto& t : slab_box) {
        for (const Vec3& v : t) {
            if (v.z > -0.2f && v.y > 0.01f && v.y < 1.99f && std::abs(v.x) < radius * std::sin(0.34f)) {
                const float r = std::sqrt(v.x * v.x + (v.z + radius) * (v.z + radius));
                off_curve = std::max(off_curve, std::abs(r - radius));
            }
        }
    }
    CHECK(off_curve <= drawn_fit_simplify + 1e-3);

    // A solid across a hole in what's drawn (a window 1.5 m square in a wall
    // 0.1 m thick, the wall's box 5 cm inside its faces) stays across the hole.
    std::vector<std::array<Vec3, 3>> window_wall;
    for (const auto& t : box(0, 6, 0, 1, 0, 0.1f)) window_wall.push_back(t);       // under the window
    for (const auto& t : box(0, 6, 2.5f, 4, 0, 0.1f)) window_wall.push_back(t);    // over it
    for (const auto& t : box(0, 2.25f, 1, 2.5f, 0, 0.1f)) window_wall.push_back(t);  // beside it
    for (const auto& t : box(3.75f, 6, 1, 2.5f, 0, 0.1f)) window_wall.push_back(t);
    std::vector<std::array<Vec3, 3>> wall_box = box(0, 6, 0, 4, -0.05f, 0.15f);  // 5 cm out of each face
    std::vector<std::array<Vec3, 3>> no_walls;
    fit_to_drawn(wall_box, no_walls, drawn_mesh(window_wall));
    const float at_window = first_hit(wall_box, Vec3{3, 1.75f, -5}, Vec3{0, 0, 1});
    CHECK(at_window > 0 && at_window < 5.0f);  // something across the window
    const float at_wall = first_hit(wall_box, Vec3{1, 3, -5}, Vec3{0, 0, 1});
    CHECK(std::abs(at_wall - 5) < 0.01f);  // on the drawn face, not 5 cm out
}

// A building's outside wall standing in a room (a cellar reaching past its
// house's wall, an upper room past its outside): left out where a room's
// floor is under it on both sides, less than 4 m down; a wall with the room
// on one side only (its own outer wall), or high over it, stays.
void test_shell_wall_left() {
    // A room's floor, x 0..10, z 0..10, at y 0.
    const std::vector<std::array<Vec3, 3>> room{{Vec3{0, 0, 0}, Vec3{10, 0, 0}, Vec3{10, 0, 10}},
                                                {Vec3{0, 0, 0}, Vec3{10, 0, 10}, Vec3{0, 0, 10}}};
    // An upright wall at x, z0..z1, y0..y1, as two triangles facing +x.
    const auto wall = [](float x, float z0, float z1, float y0, float y1) {
        return std::vector<std::array<Vec3, 3>>{{Vec3{x, y0, z0}, Vec3{x, y1, z0}, Vec3{x, y1, z1}},
                                                {Vec3{x, y0, z0}, Vec3{x, y1, z1}, Vec3{x, y0, z1}}};
    };
    const auto left = [&](const std::vector<std::array<Vec3, 3>>& triangles, size_t* dropped) {
        std::vector<std::array<Vec3, 3>> out;
        for (const auto& t : triangles) {
            for (const auto& piece : shell_wall_left(t, room, dropped)) out.push_back(piece);
        }
        return out;
    };
    const auto area = [](const std::vector<std::array<Vec3, 3>>& triangles) {
        double sum = 0;
        for (const auto& t : triangles) sum += length(cross(t[1] - t[0], t[2] - t[0])) / 2;
        return sum;
    };
    size_t dropped = 0;
    // In the room's middle, 2.5 to 3.5 m up: gone.
    CHECK(left(wall(5, 2, 8, 2.5f, 3.5f), &dropped).empty() && dropped > 0);
    // Its edge: the room on one side only. Stays whole.
    dropped = 0;
    CHECK(left(wall(10, 2, 8, 2.5f, 3.5f), &dropped).size() == 2 && dropped == 0);
    // Over it, 5 to 7 m up: out of its air. Stays whole.
    CHECK(left(wall(5, 2, 8, 5, 7), &dropped).size() == 2 && dropped == 0);
    // No room: stays whole.
    CHECK(shell_wall_left(wall(5, 2, 8, 2.5f, 3.5f)[0], {}).size() == 1);
    // Half in the room (z -6..6, 1 m high): what's over its floor goes, the rest stays.
    const auto half = left(wall(5, -6, 6, 2.5f, 3.5f), &dropped);
    CHECK(dropped > 0 && !half.empty());
    bool outside_only = true;
    for (const auto& t : half) {
        outside_only = outside_only && std::min({t[0].z, t[1].z, t[2].z}) < 0.0f;
    }
    CHECK(outside_only && area(half) > 6 - 0.75 && area(half) < 6 + 0.75);
}

// A building's outside's extent is left out in its ways in from outside
// (DoorwayIndex: the Rancher's house's box face 0.3 m out from its front
// door): a wall piece within 0.6 m of a way in's plane, across its width
// less its jambs and up to 0.3 m over its top, goes; the rest of the wall,
// a wall 1 m off the door's plane and a wall beside it stay whole.
void test_doorway_index() {
    // A door 2 m wide (x 4..6) and 3 m high (y 0..3) in the plane z = 10.
    const DoorwayIndex doorways({{Vec3{4, 0, 10}, Vec3{6, 0, 10}, Vec3{6, 3, 10}, Vec3{4, 3, 10}}});
    // An upright wall at z, x0..x1, y0..y1, as two triangles.
    const auto wall = [](float z, float x0, float x1, float y0, float y1) {
        return std::vector<std::array<Vec3, 3>>{{Vec3{x0, y0, z}, Vec3{x0, y1, z}, Vec3{x1, y1, z}},
                                                {Vec3{x0, y0, z}, Vec3{x1, y1, z}, Vec3{x1, y0, z}}};
    };
    const auto left = [&](const std::vector<std::array<Vec3, 3>>& triangles, size_t* dropped) {
        std::vector<std::array<Vec3, 3>> out;
        for (const auto& t : triangles) {
            for (const auto& piece : doorways.left_out_of(t, dropped)) out.push_back(piece);
        }
        return out;
    };
    const auto area = [](const std::vector<std::array<Vec3, 3>>& triangles) {
        double sum = 0;
        for (const auto& t : triangles) sum += length(cross(t[1] - t[0], t[2] - t[0])) / 2;
        return sum;
    };
    size_t dropped = 0;
    // A face 0.3 m out from the door, x 0..10, y 0..6: what's in the door
    // goes (about 1.7 x 3.3 m), the rest stays; nothing beside it is opened.
    const auto across = left(wall(10.3f, 0, 10, 0, 6), &dropped);
    CHECK(dropped > 0);
    CHECK(area(across) > 60 - 1.7 * 3.3 - 1.0 && area(across) < 60 - 1.7 * 3.3 + 1.0);
    bool clear = true;
    for (const auto& t : across) {
        const float x = (t[0].x + t[1].x + t[2].x) / 3, y = (t[0].y + t[1].y + t[2].y) / 3;
        clear = clear && !(x > 4.3f && x < 5.7f && y < 3.0f);
    }
    CHECK(clear);
    // 1 m off the door's plane, beside it, or over it: whole.
    dropped = 0;
    CHECK(left(wall(11.0f, 0, 10, 0, 6), &dropped).size() == 2 && dropped == 0);
    CHECK(left(wall(10.0f, 7, 10, 0, 3), &dropped).size() == 2 && dropped == 0);
    CHECK(left(wall(10.0f, 4, 6, 4, 6), &dropped).size() == 2 && dropped == 0);
    // No ways in: whole.
    CHECK(DoorwayIndex({}).left_out_of(wall(10, 0, 10, 0, 6)[0]).size() == 1);
}

// Galaxies' snapshots place a few objects off any planet (off_world): Mos
// Entha's wall at 3,093,066 m beside its row's at 3.93 m, a Talus bank
// terminal 35,000 km out of its cell. export_city leaves them out, so none of
// their collision reaches the bake's (it made World::top() on Tatooine
// 3,093 km); objects on the planet are placed as before.
void test_off_world_objects() {
    CHECK(off_world(Vec3{1393.67f, 3093066.0f, 3225.0f}));                  // Mos Entha's wall
    CHECK(off_world(Vec3{-2175.5f + 23854024.0f, 20.1f, 2352.5f - 25687476.0f}));  // the Talus terminal, moved with its shed
    CHECK(off_world(Vec3{-8464.68f, 20170.98f, -5617.58f}));               // Rori's weld sparks, 20 km up
    CHECK(off_world(Vec3{0, std::nanf(""), 0}));
    CHECK(!off_world(Vec3{1397.15f, 3.93f, 3225.0f}));                     // the wall beside it
    CHECK(!off_world(Vec3{4894.01f, 6.26f, -8461.15f}));                   // a Tatooine beam just past 8 km out
    CHECK(!off_world(Vec3{-1000.0f, 643.9f, 2000.0f}));                    // Talus's highest ground

    // A 2 m crate colliding as its box, drawn as a box a little bigger (so
    // none of its collision is cut away as drawn nowhere).
    const std::string crate = "appearance/crate.msh";
    std::vector<float> corners;
    for (int i = 0; i < 8; ++i) {
        for (const int bit : {1, 2, 4}) corners.push_back(i & bit ? 1.05f : -1.05f);
    }
    Bytes info, indices;
    put_u32(info, 1);  // positions only
    put_u32(info, 8);
    put_u32(indices, 36);
    for (const int i : {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                        2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3}) {
        indices.push_back(uint8_t(i));
        indices.push_back(0);
    }
    const Bytes drawn = form("SPS ", {form("0001", {form("0001", {chunk("NAME", text("shader/crate.sht")),
                                                                   form("0000", {form("VTXA", {form("0003", {chunk("INFO", info),
                                                                                                             chunk("DATA", floats(corners))})}),
                                                                                 chunk("INDX", indices)})})})});
    const Bytes crate_mesh = form(
        "MESH", {form("0005", {form("APPR", {form("0003", {box_extent(-5, 5), box_extent(-1, 1), form("HPTS", {})})}), drawn})});
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_city_export_off_world_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    write_tre(dir / "test.tre", {
                                    {"object/shared_crate.iff", object_template("", &crate, nullptr)},
                                    {crate, crate_mesh},
                                });
    const auto exported = [&](const std::vector<Vec3>& at) {
        CityExport city;
        city.use_nodes = true;
        city.radius = 100;
        city.bake = dir / "town";
        city.models_dir = dir / "models";
        int32_t id = 1;
        for (const Vec3& p : at) {
            SnapshotNode node;
            node.id = id++;
            node.template_name = "object/shared_crate.iff";
            node.position = p;
            city.nodes.push_back(node);
        }
        TreLibrary library(dir);
        std::ostringstream log;
        export_city(library, city, log);
        return core::load_map_collision(core::map_collision_path(city.bake));
    };
    const core::MapCollision one = exported({Vec3{0, 0, 0}});
    const core::MapCollision both = exported({Vec3{0, 0, 0}, Vec3{0, 3093066.0f, 0}});
    double top = -1e30;
    for (const auto& t : both.triangles) top = std::max({top, t.a.y, t.b.y, t.c.y});
    CHECK(!one.triangles.empty());
    CHECK(both.triangles.size() == one.triangles.size());
    CHECK(top < 10);
    std::filesystem::remove_all(dir);
}

// A hub file's [place] (a [service]'s, a [vendor]'s, a war terminal's
// Template too) with no Height stands where core::placed_floor says, on what
// the snapshot's objects make of the ground: on a crate's top under it (a
// town's raised floor), else on the terrain; one with a Height stays at it
// (the placement gate's step 3, 2026-12-31: before, every one went on the
// terrain under its Position, under the floor it was set on).
void test_placed_without_height() {
    const std::string crate = "appearance/crate.msh";
    std::vector<float> corners;
    for (int i = 0; i < 8; ++i) {
        for (const int bit : {1, 2, 4}) corners.push_back(i & bit ? 1.05f : -1.05f);
    }
    Bytes info, indices;
    put_u32(info, 1);  // positions only
    put_u32(info, 8);
    put_u32(indices, 36);
    for (const int i : {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1,
                        2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3}) {
        indices.push_back(uint8_t(i));
        indices.push_back(0);
    }
    const Bytes drawn = form("SPS ", {form("0001", {form("0001", {chunk("NAME", text("shader/crate.sht")),
                                                                   form("0000", {form("VTXA", {form("0003", {chunk("INFO", info),
                                                                                                             chunk("DATA", floats(corners))})}),
                                                                                 chunk("INDX", indices)})})})});
    const Bytes crate_mesh = form(
        "MESH", {form("0005", {form("APPR", {form("0003", {box_extent(-5, 5), box_extent(-1, 1), form("HPTS", {})})}), drawn})});
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_city_export_placed_floor_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    write_tre(dir / "test.tre", {
                                    {"object/shared_crate.iff", object_template("", &crate, nullptr)},
                                    {crate, crate_mesh},
                                });
    // Flat ground at 20 m (over the low ground's 7.8 m reach, as a hillside town's).
    const std::filesystem::path bake = dir / "town";
    std::ofstream(bake.string() + ".json") << "{\"samples\": 2, \"spacing\": 400, \"origin_x\": -200, \"origin_z\": -200}";
    const float heights[4] = {20, 20, 20, 20};
    std::ofstream(bake.string() + ".r32", std::ios::binary).write(reinterpret_cast<const char*>(heights), sizeof heights);
    std::ofstream(dir / "hub.ini") << "[place]\nTemplate = object/shared_crate.iff\nPosition = 0 0\n\n"
                                      "[place]\nTemplate = object/shared_crate.iff\nPosition = 50 0\n\n"
                                      "[place]\nTemplate = object/shared_crate.iff\nPosition = 0 30\nHeight = 24.5\n";
    CityExport city;
    city.use_nodes = true;
    city.radius = 100;
    city.bake = bake;
    city.hub = dir / "hub.ini";
    city.models_dir = dir / "models";
    SnapshotNode under;  // the snapshot's crate, its top 1 m over the ground
    under.id = 1;
    under.template_name = "object/shared_crate.iff";
    under.position = {0, 20, 0};
    city.nodes.push_back(under);
    TreLibrary library(dir);
    std::ostringstream log;
    try {
        export_city(library, city, log);
    } catch (const std::exception& error) {
        std::printf("test_placed_without_height: %s\n", error.what());
        CHECK(false);
        return;
    }
    // Each crate's height in the objects list, by where it stands (game x = -Galaxies x).
    std::vector<std::array<double, 3>> at;
    std::ifstream listed(bake.string() + ".objects.json");  // (closed before the folder's removed)
    for (std::string line; std::getline(listed, line);) {
        const size_t p = line.find("\"position\": [");
        if (line.find("shared_crate") == std::string::npos || p == std::string::npos) continue;
        std::array<double, 3> v{};
        const char* c = line.c_str() + p + 13;
        for (double& d : v) {
            char* end = nullptr;
            d = std::strtod(c, &end);
            c = end + 1;  // (past the comma)
        }
        at.push_back(v);
    }
    const auto height_at = [&](double x, double z, double near) {
        int n = 0;
        double y = 0;
        for (const auto& v : at) {
            if (std::abs(std::abs(v[0]) - x) < 0.01 && std::abs(v[2] - z) < 0.01 && std::abs(v[1] - near) < 0.5) ++n, y = v[1];
        }
        return n == 1 ? y : -1e9;
    };
    CHECK(at.size() == 4);
    CHECK(std::abs(height_at(0, 0, 20) - 20) < 0.01);     // the snapshot's own, at its height
    CHECK(std::abs(height_at(0, 0, 21) - 21) < 0.05);     // no Height, over it: on its top
    CHECK(std::abs(height_at(50, 0, 20) - 20) < 0.01);    // no Height, open ground: on the terrain
    CHECK(std::abs(height_at(0, 30, 24.5) - 24.5) < 0.01);  // a Height stays as written
    CHECK(log.str().find("no Height, on a floor") != std::string::npos);
    listed.close();
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

// The named theme-park people whose Galaxies template is a bare body wear
// SWGEmu's outfit for them (admin report 371: they stood naked), by the
// template however it's spelled; anyone else (a dressed template, whose client
// data says what it wears; Porcellus, who has one) gets nothing from it.
void test_named_npc_outfit() {
    const std::vector<std::string> huff = named_npc_outfit("object/mobile/shared_huff_darklighter.iff");
    CHECK(huff.size() == 5);
    CHECK(std::find(huff.begin(), huff.end(), "appearance/mesh/shirt_s08_m.lmg") != huff.end());
    CHECK(std::find(huff.begin(), huff.end(), "appearance/mesh/hum_m_hair_s23.lmg") != huff.end());
    CHECK(named_npc_outfit("object/mobile/huff_darklighter.iff") == huff);
    // A woman wears the women's meshes; a Rodian the human men's.
    for (const std::string& mesh : named_npc_outfit("object/mobile/shared_kaja_orzee.iff")) {
        CHECK(mesh.ends_with("_f.lmg") || mesh.find("hum_f_hair") != std::string::npos);
    }
    const std::vector<std::string> reelo = named_npc_outfit("object/mobile/shared_reelo_baruk.iff");
    CHECK(std::find(reelo.begin(), reelo.end(), "appearance/mesh/jacket_s12_m.lmg") != reelo.end());
    CHECK(!named_npc_outfit("object/mobile/shared_loam_redge.iff").empty());
    // Those with bodies of their own (admin report 385: Barada stood naked):
    // Barada his shirt, pants, boots, belt and bandolier; Mara Jade, a woman,
    // her bodysuit.
    const std::vector<std::string> barada = named_npc_outfit("object/mobile/shared_barada.iff");
    CHECK(barada.size() == 5);
    CHECK(std::find(barada.begin(), barada.end(), "appearance/mesh/bandolier_s02_m.lmg") != barada.end());
    CHECK(named_npc_outfit("object/mobile/shared_mara_jade.iff") ==
          std::vector<std::string>{"appearance/mesh/bodysuit_s15_f.lmg"});
    CHECK(named_npc_outfit("object/mobile/shared_klaatu.iff").size() == 4);
    CHECK(named_npc_outfit("object/mobile/shared_lord_hethrir.iff").size() == 2);
    for (const char* look : {"object/mobile/shared_reelo_baruk.iff", "object/mobile/shared_loam_redge.iff",
                             "object/mobile/shared_kaja_orzee.iff", "object/mobile/shared_huff_darklighter.iff",
                             "object/mobile/shared_barada.iff", "object/mobile/shared_klaatu.iff",
                             "object/mobile/shared_lord_hethrir.iff", "object/mobile/shared_mara_jade.iff"}) {
        for (const std::string& mesh : named_npc_outfit(look)) {
            CHECK(mesh.starts_with("appearance/mesh/") && mesh.ends_with(".lmg"));
        }
    }
    CHECK(named_npc_outfit("object/mobile/shared_porcellus.iff").empty());
    CHECK(named_npc_outfit("object/mobile/shared_dressed_porcellus.iff").empty());
    CHECK(named_npc_outfit("object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff").empty());
    CHECK(named_npc_outfit("").empty());
}

// Who walks with the women's walk: a species' body by its file's name, over
// a mis-tagged template's gender; a body of its own by its gender.
void test_walks_as_woman() {
    CHECK(walks_as_woman("appearance/hum_f.sat", 0));          // the cantina girl, tagged male
    CHECK(walks_as_woman("appearance/marauder_f.sat", 0));     // the Sayormi witch, tagged male
    CHECK(!walks_as_woman("appearance/bith_m.sat", 1));        // Bith men, tagged female
    CHECK(!walks_as_woman("appearance/nikto_m.sat", 1));       // the Nikto artisan trainer
    CHECK(walks_as_woman("appearance/aqualish_f_01.sat", 1));  // the Aqualish women
    CHECK(walks_as_woman("appearance/twk_f.sat", -1));
    CHECK(!walks_as_woman("appearance/hum_m.sat", -1));
    CHECK(walks_as_woman("appearance/mara_jade.sat", 1));      // bodies of their own
    CHECK(walks_as_woman("appearance/leia.sat", 1));
    CHECK(walks_as_woman("appearance/mon_mothma.sat", 1));
    CHECK(!walks_as_woman("appearance/barada.sat", 0));
    CHECK(!walks_as_woman("appearance/mara_jade.sat", -1));    // no gender: a man's
}

int main() {
    test_walks_as_woman();
    test_named_npc_outfit();
    test_off_world_objects();
    test_placed_without_height();
    test_room_terrain_holes();
    test_outside_floor_left();
    test_outside_floor_grounded();
    test_building_shell();
    test_model_drawn_floors();
    test_shell_wall_left();
    test_doorway_index();
    test_particle_effect();
    test_switching_shader();
    test_shader_colors();
    test_effect_blend();
    test_texture_renderer();
    test_datatable();
    test_templates_and_collision();
    test_floor_collision();
    test_clip_walls_to_drawn();
    test_clip_solids_to_drawn();
    test_trim_solids_to_drawn();
    test_trim_keeps_enclosed();
    test_fit_to_drawn();
    test_fit_wall_gentle_rock();
    if (failures == 0) {
        std::printf("city_export_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
