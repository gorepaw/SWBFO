#include "bf2/level.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>

#include "bf2/odf.h"

namespace swbfo::bf2 {

namespace {

template <typename T>
T read(std::span<const uint8_t> data, size_t offset) {
    if (offset + sizeof(T) > data.size()) {
        throw std::runtime_error("bf2 level: read past the end of a chunk");
    }
    T value;
    std::memcpy(&value, data.data() + offset, sizeof(T));
    return value;
}

std::string text(std::span<const uint8_t> data) {
    const auto* begin = reinterpret_cast<const char*>(data.data());
    return std::string(begin, strnlen(begin, data.size()));
}

std::string child_text(const UcfbNode& node, std::string_view tag) {
    const UcfbNode* child = node.child(tag);
    return child ? text(child->data) : std::string();
}

// Terrain ("tern"): INFO is the grid unit, height scale, min and max height
// (floats), then the grid size and the patch size in cells (uint16s). Patches
// ("PCHS"/"PTCH", row-major from the -X,-Z corner) hold vertex buffers; the
// one with a 28-byte stride has float positions local to the patch.
Terrain read_terrain(const UcfbNode& tern) {
    Terrain terrain;
    terrain.name = tern.name();
    const UcfbNode* info = tern.child("INFO");
    const UcfbNode* patches = tern.child("PCHS");
    if (info == nullptr && patches == nullptr) {
        return terrain;  // none: a map aboard a ship (Tantive IV's), cells 0
    }
    if (info == nullptr || patches == nullptr) {
        throw std::runtime_error("bf2 level: terrain without INFO or PCHS");
    }
    terrain.unit = read<float>(info->data, 0);
    terrain.cells = read<uint16_t>(info->data, 16);
    const int patch_cells = read<uint16_t>(info->data, 18);
    if (terrain.cells <= 0 || patch_cells <= 0 || terrain.cells % patch_cells != 0 || terrain.unit <= 0) {
        throw std::runtime_error("bf2 level: bad terrain size");
    }
    // Cutters: INFO is the plane count, then the bounding sphere's radius and
    // center; PLNS the planes.
    if (const UcfbNode* cuts = tern.child("CUTS")) {
        for (const UcfbNode& cutter : cuts->children) {
            const UcfbNode* cut_info = cutter.child("INFO");
            const UcfbNode* planes = cutter.child("PLNS");
            if (cutter.tag != "CUTR" || cut_info == nullptr || planes == nullptr || cut_info->data.size() < 20) {
                continue;
            }
            TerrainCut cut;
            const uint32_t count = read<uint32_t>(cut_info->data, 0);
            cut.radius = read<float>(cut_info->data, 4);
            cut.center = {read<float>(cut_info->data, 8), read<float>(cut_info->data, 12), read<float>(cut_info->data, 16)};
            for (uint32_t i = 0; i < count && (i + 1) * 16 <= planes->data.size(); ++i) {
                cut.planes.push_back({read<float>(planes->data, i * 16), read<float>(planes->data, i * 16 + 4),
                                      read<float>(planes->data, i * 16 + 8), read<float>(planes->data, i * 16 + 12)});
            }
            terrain.cuts.push_back(std::move(cut));
        }
    }
    if (const UcfbNode* layers = tern.child("LTEX")) {
        for (size_t at = 0; at < layers->data.size();) {
            const std::string name = text(layers->data.subspan(at));
            at += name.size() + 1;
            terrain.texture_layers.push_back(name);
        }
        while (!terrain.texture_layers.empty() && terrain.texture_layers.back().empty()) {
            terrain.texture_layers.pop_back();
        }
    }
    if (const UcfbNode* scales = tern.child("SCAL")) {
        for (size_t i = 0; i < terrain.texture_layers.size() && (i + 1) * 4 <= scales->data.size(); ++i) {
            terrain.texture_scales.push_back(read<float>(scales->data, i * 4));
        }
    }
    terrain.texture_scales.resize(terrain.texture_layers.size(), 1.0f);
    if (const UcfbNode* detail = tern.child("DTLX")) {
        terrain.detail_texture = text(detail->data);
    }

    const int points = terrain.cells + 1;
    const int per_row = terrain.cells / patch_cells;
    const size_t point_count = size_t(points) * points;
    terrain.heights.assign(point_count, NAN);
    terrain.layer_weights.assign(terrain.texture_layers.size(), std::vector<uint8_t>(point_count, 0));
    terrain.light.assign(point_count, {255, 255, 255});
    std::vector<bool> weighted(point_count, false);
    // Vertices off the grid: where a cutter's plane crosses a cell's edge
    // (grid units, and height).
    std::vector<std::array<float, 3>> along_cuts;
    int index = 0;
    for (const UcfbNode& patch : patches->children) {
        if (patch.tag != "PTCH") {
            continue;
        }
        const int px = index % per_row, pz = index / per_row;
        ++index;
        // INFO: the number of layers used, then their slots.
        std::vector<size_t> slots;
        if (const UcfbNode* patch_info = patch.child("INFO"); patch_info && !patch_info->data.empty()) {
            const size_t used = std::min<size_t>(patch_info->data[0], 3);
            for (size_t i = 0; i < used && 1 + i < patch_info->data.size(); ++i) {
                slots.push_back(patch_info->data[1 + i]);
            }
        }
        // The geometry buffer (28-byte vertices: float position local to the
        // patch, float normal, D3D color = baked light) and its compressed
        // copy (16 bytes: int16 position and w, normal, color), whose spare
        // bytes hold the layers' weights: color alpha for the first layer,
        // normal w for the second, position w for the third. (Found by
        // matching shared edge vertices between patches.)
        const UcfbNode* geometry = nullptr;
        const UcfbNode* compressed = nullptr;
        for (const UcfbNode& buffer : patch.children) {
            if (buffer.tag == "VBUF" && read<uint32_t>(buffer.data, 4) == 28 && !geometry) {
                geometry = &buffer;
            } else if (buffer.tag == "VBUF" && read<uint32_t>(buffer.data, 4) == 16 && !compressed) {
                compressed = &buffer;
            }
        }
        if (geometry == nullptr) {
            continue;
        }
        const uint32_t count = read<uint32_t>(geometry->data, 0);
        if (compressed != nullptr && read<uint32_t>(compressed->data, 0) != count) {
            compressed = nullptr;
        }
        for (uint32_t i = 0; i < count; ++i) {
            const size_t at = 12 + size_t(i) * 28;
            const float x = read<float>(geometry->data, at) / float(terrain.unit);
            const float y = read<float>(geometry->data, at + 4);
            const float z = read<float>(geometry->data, at + 8) / float(terrain.unit);
            // Vertices off the grid (along cuts): kept to work out the
            // heights of the grid points the cut took away (below).
            if (std::abs(x - std::round(x)) > 1e-3f || std::abs(z - std::round(z)) > 1e-3f) {
                along_cuts.push_back({float(px * patch_cells) + x, y, float(pz * patch_cells) + z});
                continue;
            }
            const int gx = px * patch_cells + int(std::lround(x));
            const int gz = pz * patch_cells + int(std::lround(z));
            if (gx < 0 || gx >= points || gz < 0 || gz >= points) {
                continue;
            }
            const size_t point = size_t(gz) * points + size_t(gx);
            terrain.heights[point] = y;
            terrain.light[point] = {read<uint8_t>(geometry->data, at + 26), read<uint8_t>(geometry->data, at + 25),
                                    read<uint8_t>(geometry->data, at + 24)};
            if (compressed != nullptr && !slots.empty() && !weighted[point]) {
                const size_t c = 12 + size_t(i) * 16;
                const uint8_t weights[3] = {read<uint8_t>(compressed->data, c + 15),
                                            read<uint8_t>(compressed->data, c + 11),
                                            read<uint8_t>(compressed->data, c + 6)};
                for (size_t slot = 0; slot < slots.size(); ++slot) {
                    if (slots[slot] < terrain.layer_weights.size()) {
                        terrain.layer_weights[slots[slot]][point] = weights[slot];
                    }
                }
                weighted[point] = true;
            }
        }
    }
    // Points no patch weighted get the first layer.
    if (!terrain.layer_weights.empty()) {
        for (size_t point = 0; point < point_count; ++point) {
            if (!weighted[point]) {
                terrain.layer_weights[0][point] = 255;
            }
        }
    }
    for (float& h : terrain.heights) {
        terrain.missing += std::isnan(h) ? 1 : 0;
    }
    // Grid points inside a cutter: the munger took them away and cut the
    // cells round them along the cutter's planes, adding a vertex where a
    // plane crosses a cell's edge, at the terrain's height there. Such a
    // vertex lies between a point still there and one taken away, so the
    // taken one's height follows from the two. (Hoth's hangar doorways: the
    // trench's floor runs on into each, under its cutter; the mean of the
    // neighbours, the hill over the doorway and the floor, stood a wall 20 m
    // high across the doorway, the cutter taking only its foot.)
    {
        std::vector<double> sum(point_count, 0);
        std::vector<int> estimates(point_count, 0);
        const auto at = [&](int x, int z) { return size_t(z) * points + size_t(x); };
        // A vertex on the edge from grid point a to b (grid units): if one is
        // there and the other isn't, the other's height. Not from a vertex
        // right by the known end (a little error there grows by the edge's
        // length over its distance).
        const auto edge = [&](const std::array<float, 3>& v, int ax, int az, int bx, int bz) {
            if (ax < 0 || az < 0 || bx < 0 || bz < 0 || ax >= points || az >= points || bx >= points ||
                bz >= points) {
                return;
            }
            const float ha = terrain.heights[at(ax, az)], hb = terrain.heights[at(bx, bz)];
            if (std::isnan(ha) == std::isnan(hb)) {
                return;
            }
            const bool a_known = !std::isnan(ha);
            const int kx = a_known ? ax : bx, kz = a_known ? az : bz;
            const int mx = a_known ? bx : ax, mz = a_known ? bz : az;
            const double length = std::hypot(double(mx - kx), double(mz - kz));
            const double t = std::hypot(double(v[0]) - kx, double(v[2]) - kz) / length;
            if (t < 0.1 || t > 1.0001) {
                return;
            }
            const double known = a_known ? ha : hb;
            sum[at(mx, mz)] += known + (double(v[1]) - known) / t;
            ++estimates[at(mx, mz)];
        };
        for (const auto& v : along_cuts) {
            const float fx = v[0] - std::floor(v[0]), fz = v[2] - std::floor(v[2]);
            const int x0 = int(std::floor(v[0])), z0 = int(std::floor(v[2]));
            const bool on_x = fx < 1e-3f || fx > 1 - 1e-3f, on_z = fz < 1e-3f || fz > 1 - 1e-3f;
            if (on_z && !on_x) {  // along a row
                const int z = int(std::lround(v[2]));
                edge(v, x0, z, x0 + 1, z);
            } else if (on_x && !on_z) {  // along a column
                const int x = int(std::lround(v[0]));
                edge(v, x, z0, x, z0 + 1);
            } else if (std::abs(fx + fz - 1) < 1e-3f) {  // a cell's diagonal, one way
                edge(v, x0 + 1, z0, x0, z0 + 1);
            } else if (std::abs(fx - fz) < 1e-3f) {  // or the other
                edge(v, x0, z0, x0 + 1, z0 + 1);
            }
        }
        for (size_t point = 0; point < point_count; ++point) {
            if (estimates[point] > 0) {
                terrain.heights[point] = float(sum[point] / estimates[point]);
            }
        }
    }
    // Holes left: take the mean of known neighbours (repeating outward).
    for (int pass = 0; pass < points && terrain.missing > 0; ++pass) {
        std::vector<float> next = terrain.heights;
        for (int z = 0; z < points; ++z) {
            for (int x = 0; x < points; ++x) {
                if (!std::isnan(terrain.heights[size_t(z) * points + x])) {
                    continue;
                }
                double sum = 0;
                int known = 0;
                for (const auto [dx, dz] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) {
                    const int nx = x + dx, nz = z + dz;
                    if (nx >= 0 && nx < points && nz >= 0 && nz < points &&
                        !std::isnan(terrain.heights[size_t(nz) * points + nx])) {
                        sum += terrain.heights[size_t(nz) * points + nx];
                        ++known;
                    }
                }
                if (known > 0) {
                    next[size_t(z) * points + x] = float(sum / known);
                }
            }
        }
        terrain.heights = std::move(next);
        bool done = true;
        for (const float h : terrain.heights) {
            done = done && !std::isnan(h);
        }
        if (done) {
            break;
        }
    }
    for (float& h : terrain.heights) {
        h = std::isnan(h) ? 0.0f : h;
    }
    return terrain;
}

// An "inst" or "regn": INFO {TYPE, NAME, XFRM (3x3 rotation, then position),
// SIZE (regions)}, then PROP chunks (a name hash and a string).
WorldItem read_item(const UcfbNode& node, const std::string& layer) {
    WorldItem item;
    item.layer = layer;
    const UcfbNode* info = node.child("INFO");
    if (info == nullptr) {
        throw std::runtime_error("bf2 level: " + node.tag + " without INFO");
    }
    item.type = child_text(*info, "TYPE");
    item.name = child_text(*info, "NAME");
    if (const UcfbNode* xfrm = info->child("XFRM")) {
        for (size_t i = 0; i < 9; ++i) {
            item.rotation[i] = read<float>(xfrm->data, i * 4);
        }
        for (size_t i = 0; i < 3; ++i) {
            item.position[i] = read<float>(xfrm->data, 36 + i * 4);
        }
    }
    if (const UcfbNode* size = info->child("SIZE")) {
        for (size_t i = 0; i < 3; ++i) {
            item.size[i] = read<float>(size->data, i * 4);
        }
    }
    for (const UcfbNode& child : node.children) {
        if (child.tag == "PROP" && child.data.size() >= 4) {
            item.properties.emplace_back(read<uint32_t>(child.data, 0), text(child.data.subspan(4)));
        }
    }
    return item;
}

// A "BARR": INFO {NAME, XFRM, SIZE (half extents x, y, z), FLAG}.
LevelBarrier read_barrier(const UcfbNode& node, const std::string& layer) {
    LevelBarrier barrier;
    barrier.layer = layer;
    const UcfbNode* info = node.child("INFO");
    const UcfbNode* xfrm = info ? info->child("XFRM") : nullptr;
    const UcfbNode* size = info ? info->child("SIZE") : nullptr;
    if (xfrm == nullptr || size == nullptr || xfrm->data.size() < 48 || size->data.size() < 12) {
        throw std::runtime_error("bf2 level: malformed BARR");
    }
    barrier.name = child_text(*info, "NAME");
    for (size_t i = 0; i < 9; ++i) {
        barrier.rotation[i] = read<float>(xfrm->data, i * 4);
    }
    for (size_t i = 0; i < 3; ++i) {
        barrier.position[i] = read<float>(xfrm->data, 36 + i * 4);
    }
    barrier.half_size = {read<float>(size->data, 0), read<float>(size->data, 8)};
    if (const UcfbNode* flag = info->child("FLAG"); flag && flag->data.size() >= 4) {
        barrier.flags = read<uint32_t>(flag->data, 0);
    }
    return barrier;
}

// A "path" chunk holds a layer's paths as config records: Path = <name>,
// then a scope whose "Nodes" scope has one "Node" scope per point
// (Position, Rotation, ...). Positions are converted to the world layers'
// coordinates.
void read_paths(const UcfbNode& chunk, std::vector<LevelPath>& paths) {
    const UcfbNode* name = chunk.child("NAME");
    const uint32_t group = name && name->data.size() >= 4 ? read<uint32_t>(name->data, 0) : 0;
    const uint32_t path_hash = odf_hash("Path");
    const uint32_t nodes_hash = odf_hash("Nodes");
    const uint32_t position_hash = odf_hash("Position");
    const uint32_t rotation_hash = odf_hash("Rotation");
    for (size_t i = 0; i < chunk.children.size(); ++i) {
        const UcfbNode& node = chunk.children[i];
        if (node.tag != "DATA" || i + 1 >= chunk.children.size() || chunk.children[i + 1].tag != "SCOP") {
            continue;
        }
        const ConfigRecord record = read_config_record(node.data);
        if (record.name != path_hash) {
            continue;
        }
        LevelPath path{record.text, group, {}};
        const UcfbNode& scope = chunk.children[i + 1];
        for (size_t j = 0; j + 1 < scope.children.size(); ++j) {
            if (scope.children[j].tag != "DATA" || read_config_record(scope.children[j].data).name != nodes_hash) {
                continue;
            }
            for (const UcfbNode& node_scope : scope.children[j + 1].children) {
                if (node_scope.tag != "SCOP") {
                    continue;
                }
                PathNode point;
                for (const UcfbNode& field : node_scope.children) {
                    if (field.tag != "DATA") {
                        continue;
                    }
                    const ConfigRecord value = read_config_record(field.data);
                    if (value.name == position_hash && value.numbers.size() >= 3) {
                        // Paths store z the other way around from the world
                        // layers (found by matching command posts' spawn
                        // paths to their posts).
                        point.position = {value.numbers[0], value.numbers[1], -value.numbers[2]};
                    } else if (value.name == rotation_hash && value.numbers.size() >= 4) {
                        point.rotation = {value.numbers[0], value.numbers[1], value.numbers[2], value.numbers[3]};
                    }
                }
                path.nodes.push_back(point);
            }
            break;
        }
        paths.push_back(std::move(path));
    }
}

// A "bnd_" chunk lists a group's boundaries as config records: Boundary,
// then a scope of "Path" records, each the hash of a path's name (stored
// in a number's place).
void read_boundaries(const UcfbNode& chunk, std::vector<std::pair<uint32_t, uint32_t>>& boundary_paths) {
    const UcfbNode* name = chunk.child("NAME");
    const uint32_t group = name && name->data.size() >= 4 ? read<uint32_t>(name->data, 0) : 0;
    const uint32_t path_hash = odf_hash("Path");
    for (const UcfbNode& scope : chunk.children) {
        if (scope.tag != "SCOP") {
            continue;
        }
        for (const UcfbNode& field : scope.children) {
            if (field.tag != "DATA") {
                continue;
            }
            const ConfigRecord record = read_config_record(field.data);
            if (record.name == path_hash && record.numbers.size() == 1) {
                // The bits as stored (past the name and count), not as a float.
                boundary_paths.push_back({group, read<uint32_t>(field.data, 5)});
            }
        }
    }
}

// Calls `visit(record, scope)` for each record among a config chunk's (or
// scope's) children; `scope` is the SCOP right after it, or nullptr.
template <class Visitor>
void for_each_record(const UcfbNode& node, Visitor&& visit) {
    for (size_t i = 0; i < node.children.size(); ++i) {
        if (node.children[i].tag != "DATA") {
            continue;
        }
        const UcfbNode* scope =
            i + 1 < node.children.size() && node.children[i + 1].tag == "SCOP" ? &node.children[i + 1] : nullptr;
        visit(read_config_record(node.children[i].data), scope);
    }
}

std::array<float, 3> first3(const std::vector<float>& numbers) {
    std::array<float, 3> out{};
    for (size_t i = 0; i < 3 && i < numbers.size(); ++i) {
        out[i] = numbers[i];
    }
    return out;
}

// "sky_": a sky-info scope (fog color, view ranges) and DomeInfo (the dome's
// texture, and DomeModel scopes naming its geometry).
void read_sky(const UcfbNode& chunk, LevelSky& sky) {
    const uint32_t fog_color = odf_hash("FogColor"), near_range = odf_hash("NearSceneRange");
    const uint32_t fog_range = odf_hash("FogRange"), far_range = odf_hash("FarSceneRange");
    const uint32_t dome_info = odf_hash("DomeInfo"), texture = odf_hash("Texture");
    const uint32_t dome_model = odf_hash("DomeModel"), geometry = odf_hash("Geometry");
    const uint32_t offset = odf_hash("Offset"), movement_scale = odf_hash("MovementScale");
    const uint32_t rotation_speed = odf_hash("RotationSpeed");
    for_each_record(chunk, [&](const ConfigRecord& section, const UcfbNode* scope) {
        if (scope == nullptr) {
            return;
        }
        for_each_record(*scope, [&](const ConfigRecord& record, const UcfbNode* inner) {
            if (record.name == fog_color) {
                sky.fog_color = first3(record.numbers);
                sky.fog = true;
            } else if (record.name == near_range) {
                sky.near_scene_range = record.numbers;
            } else if (record.name == fog_range) {
                sky.fog_range = record.numbers;
            } else if (record.name == far_range && sky.far_scene_range.empty()) {
                sky.far_scene_range = record.numbers;  // (the first: Kashyyyk's gives two)
            } else if (section.name == dome_info && record.name == texture) {
                sky.dome_texture = record.text;
            } else if (section.name == dome_info && record.name == dome_model && inner != nullptr) {
                SkyDomeModel dome;
                for_each_record(*inner, [&](const ConfigRecord& model, const UcfbNode*) {
                    if (model.name == geometry) {
                        dome.geometry = model.text;
                    } else if (model.name == offset && !model.numbers.empty()) {
                        dome.offset = model.numbers[0];
                    } else if (model.name == movement_scale && !model.numbers.empty()) {
                        dome.movement_scale = model.numbers[0];
                    } else if (model.name == rotation_speed && !model.numbers.empty()) {
                        dome.rotation_speed = model.numbers[0];
                    }
                });
                if (!dome.geometry.empty()) {  // (one of Geonosis's names none)
                    sky.dome_models.push_back(dome);
                }
            }
        });
    });
}

// "lght": Light("name", ...) scopes (Type, Rotation, Position, Color, Range)
// and GlobalLights (the sun's name, the ambient colors).
void read_lights(const UcfbNode& chunk, Level& level) {
    const uint32_t light = odf_hash("Light"), global = odf_hash("GlobalLights");
    const uint32_t type = odf_hash("Type"), rotation = odf_hash("Rotation"), position = odf_hash("Position");
    const uint32_t color = odf_hash("Color"), range = odf_hash("Range"), baked = odf_hash("Static");
    const uint32_t light1 = odf_hash("Light1"), light2 = odf_hash("Light2"), top = odf_hash("Top"),
                   bottom = odf_hash("Bottom");
    for_each_record(chunk, [&](const ConfigRecord& section, const UcfbNode* scope) {
        if (scope == nullptr) {
            return;
        }
        if (section.name == light) {
            LevelLight l;
            l.name = section.text;
            for_each_record(*scope, [&](const ConfigRecord& r, const UcfbNode*) {
                if (r.name == type && !r.numbers.empty()) {
                    l.type = int(r.numbers[0]);
                } else if (r.name == rotation && r.numbers.size() >= 4) {
                    l.rotation = {r.numbers[0], r.numbers[1], r.numbers[2], r.numbers[3]};
                } else if (r.name == position) {
                    // Like paths, lights store z the other way around (the
                    // lamps' lights sit on the lamp props with z negated).
                    l.position = first3(r.numbers);
                    l.position[2] = -l.position[2];
                } else if (r.name == color) {
                    l.color = first3(r.numbers);
                } else if (r.name == range && !r.numbers.empty()) {
                    l.range = r.numbers[0];
                } else if (r.name == baked) {
                    l.baked = true;
                }
            });
            level.lights.push_back(l);
        } else if (section.name == global) {
            for_each_record(*scope, [&](const ConfigRecord& r, const UcfbNode*) {
                if (r.name == light1) {
                    level.sky.sun = r.text;
                } else if (r.name == light2) {
                    level.sky.back = r.text;
                } else if (r.name == top) {
                    level.sky.ambient_top = first3(r.numbers);
                } else if (r.name == bottom) {
                    level.sky.ambient_bottom = first3(r.numbers);
                }
            });
        }
    });
}

// "WATR" (in the terrain): INFO {cells per side, an unknown 2, cell size,
// half the grid's extent along x and z, an unknown 1}; a LAYR per layer {name,
// an unknown 10 on every map, height, U and V velocity, U and V repeat, RGBA
// color}; WMAP, 4 bits per cell, two cells a byte, the first in the high
// nibble. (The grid's size, centring and nibble order were found by matching
// Dagobah's water cells to its swamp pools; heights match other maps' water,
// e.g. Yavin's -72.5 over terrain from -74.5.) ASSUMPTION: a cell's low three
// bits are its layer number (nibbles of 9 occur on maps with one layer).
LevelWater read_water(const UcfbNode& watr) {
    LevelWater water;
    const UcfbNode* info = watr.child("INFO");
    const UcfbNode* cells = watr.child("WMAP");
    if (info == nullptr || cells == nullptr) {
        return water;
    }
    const int count = int(read<uint32_t>(info->data, 0));
    const float size = read<float>(info->data, 8);
    if (count <= 0 || count > 4096 || !(size > 0) || cells->data.size() < size_t(count) * size_t(count) / 2) {
        throw std::runtime_error("bf2 level: bad water map");
    }
    water.cells = count;
    water.cell_size = size;
    water.origin = {-read<float>(info->data, 12), -read<float>(info->data, 16)};
    for (const UcfbNode& layer : watr.children) {
        if (layer.tag != "LAYR") {
            continue;
        }
        WaterLayer out;
        out.name = text(layer.data);
        const size_t at = out.name.size() + 1;
        out.height = read<float>(layer.data, at + 4);
        out.velocity = {read<float>(layer.data, at + 8), read<float>(layer.data, at + 12)};
        out.repeat = {read<float>(layer.data, at + 16), read<float>(layer.data, at + 20)};
        for (size_t i = 0; i < 4; ++i) {
            out.color[i] = read<uint8_t>(layer.data, at + 24 + i);
        }
        water.layers.push_back(out);
    }
    water.map.resize(size_t(count) * size_t(count));
    for (size_t i = 0; i < water.map.size(); ++i) {
        const uint8_t pair = cells->data[i / 2];
        water.map[i] = uint8_t(((i % 2 == 0) ? pair >> 4 : pair) & 7);
    }
    return water;
}

// "fx__": Effect("name") records, each followed by a scope of properties.
// (Particle effects, also "fx__", are named by other records and skipped.)
void read_effects(const UcfbNode& chunk, std::vector<LevelEffect>& effects) {
    const uint32_t effect = odf_hash("Effect");
    for_each_record(chunk, [&](const ConfigRecord& record, const UcfbNode* scope) {
        if (record.name != effect || scope == nullptr) {
            return;
        }
        LevelEffect out{record.text, {}};
        for_each_record(*scope, [&](const ConfigRecord& property, const UcfbNode*) {
            out.properties.push_back(property);
        });
        effects.push_back(std::move(out));
    });
}

// The chunks in `bytes` (tag, payload), whether or not the parser took
// them for children.
std::vector<std::pair<std::string, std::span<const uint8_t>>> chunks_in(std::span<const uint8_t> bytes) {
    std::vector<std::pair<std::string, std::span<const uint8_t>>> out;
    size_t at = 0;
    while (at + 8 <= bytes.size()) {
        const uint32_t size = read<uint32_t>(bytes, at + 4);
        if (at + 8 + size > bytes.size()) {
            break;
        }
        out.emplace_back(std::string(reinterpret_cast<const char*>(bytes.data() + at), 4), bytes.subspan(at + 8, size));
        at += 8 + ((size + 3) & ~size_t(3));
    }
    return out;
}

// "anim": INFO (name, length, loop and local flags), then POSK and ROTK
// keys (time, x, y, z, interpolation, spline handles).
WorldAnimation read_world_animation(const UcfbNode& node) {
    WorldAnimation animation;
    for (const auto& [tag, data] : chunks_in(node.data)) {
        if (tag == "INFO") {
            animation.name = text(data);
            const size_t after = animation.name.size() + 1;
            if (data.size() >= after + 4) {
                animation.length = read<float>(data, after);
            }
            animation.loop = data.size() > after + 4 && data[after + 4] != 0;
            animation.local = data.size() > after + 5 && data[after + 5] != 0;
        } else if ((tag == "POSK" || tag == "ROTK") && data.size() >= 16) {
            WorldAnimation::Key key{read<float>(data, 0), {read<float>(data, 4), read<float>(data, 8), read<float>(data, 12)}};
            (tag == "POSK" ? animation.positions : animation.rotations).push_back(key);
        }
    }
    return animation;
}

// "anmg": INFO (name, play at start), then ANIM (animation, object).
WorldAnimationGroup read_world_animation_group(const UcfbNode& node) {
    WorldAnimationGroup group;
    for (const auto& [tag, data] : chunks_in(node.data)) {
        if (tag == "INFO") {
            group.name = text(data);
            group.play_at_start = data.size() > group.name.size() + 1 && data[group.name.size() + 1] != 0;
        } else if (tag == "ANIM") {
            const std::string animation = text(data);
            const std::string object = animation.size() + 1 < data.size() ? text(data.subspan(animation.size() + 1)) : "";
            group.members.emplace_back(animation, object);
        }
    }
    return group;
}

// `group` is the enclosing sublevel's name hash (0 at the top: a base
// layer's paths are grouped under its own name's hash).
void read_tree(const UcfbNode& node, Level& level, uint32_t group) {
    for (const UcfbNode& child : node.children) {
        if (child.tag == "lvl_") {
            level.sublevels.push_back({child.name_hash, {}});
            read_tree(child, level, child.name_hash);
        } else if (child.tag == "tern" && level.terrain.cells == 0) {
            level.terrain = read_terrain(child);
            if (const UcfbNode* watr = child.child("WATR")) {
                level.water = read_water(*watr);
            }
        } else if (child.tag == "fx__") {
            read_effects(child, level.effects);
        } else if (child.tag == "wrld") {
            const std::string layer = child.name();
            level.layers.push_back(layer);
            level.layer_groups[layer] = group != 0 ? group : odf_hash(layer);
            if (group != 0 && !level.sublevels.empty() && level.sublevels.back().first == group) {
                level.sublevels.back().second.push_back(layer);
            }
            for (const UcfbNode& item : child.children) {
                if (item.tag == "inst") {
                    level.objects.push_back(read_item(item, layer));
                    level.objects.back().sublevel = group;
                } else if (item.tag == "regn") {
                    level.regions.push_back(read_item(item, layer));
                    level.regions.back().sublevel = group;
                } else if (item.tag == "BARR") {
                    level.barriers.push_back(read_barrier(item, layer));
                    level.barriers.back().sublevel = group;
                } else if (item.tag == "anim") {
                    level.animations.push_back(read_world_animation(item));
                } else if (item.tag == "anmg") {
                    level.animation_groups.push_back(read_world_animation_group(item));
                    level.animation_groups.back().layer = layer;
                    level.animation_groups.back().sublevel = group;
                }
            }
        } else if (child.tag == "path") {
            read_paths(child, level.paths);
        } else if (child.tag == "bnd_") {
            read_boundaries(child, level.boundary_paths);
        } else if (child.tag == "sky_") {
            read_sky(child, level.sky);
        } else if (child.tag == "lght") {
            read_lights(child, level);
        }
    }
}

} // namespace

std::array<std::array<float, 2>, 4> LevelBarrier::corners() const {
    // The local x axis is the rotation's first column, z its third.
    const auto& r = rotation;
    std::array<std::array<float, 2>, 4> out{};
    const float signs[4][2] = {{1, 1}, {1, -1}, {-1, -1}, {-1, 1}};
    for (size_t i = 0; i < 4; ++i) {
        const float a = signs[i][0] * half_size[0], b = signs[i][1] * half_size[1];
        out[i] = {position[0] + a * r[0] + b * r[6], position[2] + a * r[2] + b * r[8]};
    }
    return out;
}

const WaterLayer* LevelWater::at(int column, int row) const {
    if (column < 0 || row < 0 || column >= cells || row >= cells) {
        return nullptr;
    }
    const uint8_t layer = map[size_t(row) * size_t(cells) + size_t(column)];
    if (layer == 0 || layers.empty()) {
        return nullptr;
    }
    return &layers[std::min<size_t>(layer, layers.size()) - 1];
}

const ConfigRecord* LevelEffect::get(std::string_view property) const {
    const uint32_t hash = odf_hash(property);
    for (const ConfigRecord& record : properties) {
        if (record.name == hash) {
            return &record;
        }
    }
    return nullptr;
}

const LevelEffect* Level::effect(std::string_view name) const {
    for (const LevelEffect& e : effects) {
        if (e.name.size() == name.size() &&
            std::equal(e.name.begin(), e.name.end(), name.begin(),
                       [](char a, char b) { return std::tolower(uint8_t(a)) == std::tolower(uint8_t(b)); })) {
            return &e;
        }
    }
    return nullptr;
}

std::string WorldItem::get(std::string_view property) const {
    const uint32_t hash = odf_hash(property);
    std::string value;
    for (const auto& [key, text_value] : properties) {
        if (key == hash) {
            value = text_value;
        }
    }
    return value;
}

const WorldItem* Level::region(std::string_view name, uint32_t sublevel) const {
    const auto same = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() &&
               std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return std::tolower(x) == std::tolower(y); });
    };
    const WorldItem* any = nullptr;
    for (const WorldItem& r : regions) {
        if (!name.empty() && (same(r.name, name) || same(r.get("Name"), name))) {
            if (r.sublevel == sublevel) {
                return &r;
            }
            any = any ? any : &r;
        }
    }
    return any;
}

const LevelPath* Level::path(std::string_view name, std::string_view layer) const {
    const auto group = layer_groups.find(std::string(layer));
    const LevelPath* any = nullptr;
    for (const LevelPath& p : paths) {
        if (p.name == name) {
            if (group != layer_groups.end() && p.group == group->second) {
                return &p;
            }
            any = any ? any : &p;
        }
    }
    return any;
}

const LevelPath* Level::path_in(std::string_view name, uint32_t group) const {
    const LevelPath* any = nullptr;
    const uint32_t hash = odf_hash(name);  // ignores case
    for (const LevelPath& p : paths) {
        if (!name.empty() && odf_hash(p.name) == hash) {
            if (p.group == group) {
                return &p;
            }
            any = any ? any : &p;
        }
    }
    return any;
}

ConfigRecord read_config_record(std::span<const uint8_t> data) {
    ConfigRecord record;
    record.name = read<uint32_t>(data, 0);
    const uint8_t count = read<uint8_t>(data, 4);
    const std::span<const uint8_t> values = data.subspan(5);
    // A string first: its offset is just past the values, where its length
    // and text are. (No float stores those bit patterns: they're denormals.)
    size_t first_number = 0;
    const size_t string_at = size_t(count) * 4;
    if (count >= 1 && values.size() > string_at + 4 && read<uint32_t>(values, 0) == string_at) {
        const uint32_t length = read<uint32_t>(values, string_at);
        if (string_at + 4 + size_t(length) <= values.size()) {
            record.text = text(values.subspan(string_at + 4, length));
            first_number = 1;
        }
    }
    for (size_t i = first_number; i < count && (i + 1) * 4 <= values.size(); ++i) {
        record.numbers.push_back(read<float>(values, i * 4));
    }
    return record;
}

Level read_level(const UcfbNode& root) {
    Level level;
    read_tree(root, level, 0);
    if (level.terrain.cells == 0 && level.terrain.name.empty()) {  // a ship's has a name, no grid
        throw std::runtime_error("bf2 level: no terrain (tern) chunk");
    }
    return level;
}

bool merge_sky_sublevel(const UcfbNode& root, uint32_t sublevel_hash, LevelSky& sky) {
    bool found = false;
    for (const UcfbNode& child : root.children) {
        if (child.tag == "lvl_" && child.name_hash == sublevel_hash) {
            for (const UcfbNode& sub : child.children) {
                if (sub.tag == "sky_") {
                    read_sky(sub, sky);
                    found = true;
                }
            }
        } else if (child.tag == "ucfb" || child.tag == "lvl_") {
            if (merge_sky_sublevel(child, sublevel_hash, sky)) {
                found = true;
            }
        }
    }
    return found;
}

} // namespace swbfo::bf2
