#include "bf2/model_export.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <optional>
#include <set>
#include <stdexcept>

#include "bf2/hash.h"
#include "swg/gltf.h"
#include "swg/image.h"

namespace swbfo::bf2 {

std::string lowercase(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

void AssetLibrary::add(std::vector<uint8_t> bytes) {
    files_.push_back(std::move(bytes));
    roots_.push_back(parse_ucfb(files_.back()));
    index(roots_.back());
    classes_.add(roots_.back());
}

void AssetLibrary::add_sublevel(std::vector<uint8_t> bytes, uint32_t sublevel_hash) {
    files_.push_back(std::move(bytes));
    roots_.push_back(parse_ucfb(files_.back()));
    const auto walk = [&](auto& self, const UcfbNode& node) -> void {
        for (const UcfbNode& child : node.children) {
            if (child.tag == "lvl_" && child.name_hash == sublevel_hash) {
                index(child);
                classes_.add(child);
            } else if (child.tag == "ucfb" || child.tag == "lvl_") {
                self(self, child);
            }
        }
    };
    walk(walk, roots_.back());
}

void AssetLibrary::index(const UcfbNode& node) {
    for (const UcfbNode& child : node.children) {
        if (child.tag == "lvl_") {
            index(child);
        } else if (child.tag == "modl") {
            models_.try_emplace(lowercase(child.name()), &child);
        } else if (child.tag == "gmod") {
            // Resolved when looked up: the LOD's modl may come later.
            if (const UcfbNode* lod = child.child("LOD0")) {
                const auto* text = reinterpret_cast<const char*>(lod->data.data());
                lod_names_.try_emplace(lowercase(child.name()),
                                       lowercase(std::string(text, strnlen(text, lod->data.size()))));
            }
        } else if (child.tag == "skel") {
            if (const UcfbNode* info = child.child("INFO")) {
                const auto* text = reinterpret_cast<const char*>(info->data.data());
                skeletons_.try_emplace(lowercase(std::string(text, strnlen(text, info->data.size()))), &child);
            }
        } else if (child.tag == "zaa_") {
            banks_.try_emplace(lowercase(child.name()), &child);
        } else if (child.tag == "tex_") {
            textures_.try_emplace(lowercase(child.name()), &child);
        } else if (child.tag == "coll") {
            meshes_.try_emplace(lowercase(child.name()), &child);
        } else if (child.tag == "prim") {
            if (const UcfbNode* info = child.child("INFO")) {
                const auto* text = reinterpret_cast<const char*>(info->data.data());
                primitives_.try_emplace(lowercase(std::string(text, strnlen(text, info->data.size()))), &child);
            }
        }
    }
}

const UcfbNode* AssetLibrary::model(std::string_view name) const {
    const std::string key = lowercase(name);
    if (const auto it = models_.find(key); it != models_.end()) {
        return it->second;
    }
    if (const auto lod = lod_names_.find(key); lod != lod_names_.end()) {
        if (const auto it = models_.find(lod->second); it != models_.end()) {
            return it->second;
        }
    }
    return nullptr;
}

const UcfbNode* AssetLibrary::skeleton(std::string_view model) const {
    const auto it = skeletons_.find(lowercase(model));
    return it == skeletons_.end() ? nullptr : it->second;
}

void AssetLibrary::unturn_bone(std::string_view model, std::string_view bone) {
    unturned_[lowercase(model)].insert(lowercase(bone));
}

Skeleton AssetLibrary::read_skeleton_of(std::string_view model) const {
    Skeleton skeleton;
    if (const UcfbNode* skel = this->skeleton(model)) {
        skeleton = read_skeleton(*skel);
    }
    if (const auto it = unturned_.find(lowercase(model)); it != unturned_.end()) {
        for (ModelBone& bone : skeleton.bones) {
            if (it->second.count(lowercase(bone.name))) bone.rotation = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        }
    }
    return skeleton;
}

const UcfbNode* AssetLibrary::texture(std::string_view name) const {
    const auto it = textures_.find(lowercase(name));
    return it == textures_.end() ? nullptr : it->second;
}

const UcfbNode* AssetLibrary::collision_mesh(std::string_view model) const {
    const auto it = meshes_.find(lowercase(model));
    return it == meshes_.end() ? nullptr : it->second;
}

const UcfbNode* AssetLibrary::collision_primitives(std::string_view model) const {
    const auto it = primitives_.find(lowercase(model));
    return it == primitives_.end() ? nullptr : it->second;
}

namespace {

using Point = std::array<float, 3>;

// A primitive's surface in its own space, as triangles.
std::vector<std::array<Point, 3>> tessellate(const CollisionPrimitive& primitive) {
    std::vector<std::array<Point, 3>> out;
    const auto quad = [&](Point a, Point b, Point c, Point d) {
        out.push_back({a, b, c});
        out.push_back({a, c, d});
    };
    const auto& s = primitive.size;
    if (primitive.shape == CollisionPrimitive::box) {
        const auto corner = [&](int i) {
            return Point{i & 1 ? s[0] : -s[0], i & 2 ? s[1] : -s[1], i & 4 ? s[2] : -s[2]};
        };
        const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
        for (const auto& f : faces) {
            quad(corner(f[0]), corner(f[1]), corner(f[2]), corner(f[3]));
        }
    } else if (primitive.shape == CollisionPrimitive::cylinder) {
        constexpr int sides = 12;
        const float radius = s[0], half = s[1] / 2;
        const auto rim = [&](int i, float y) {
            const double angle = 2 * 3.14159265358979 * i / sides;
            return Point{float(radius * std::cos(angle)), y, float(radius * std::sin(angle))};
        };
        for (int i = 0; i < sides; ++i) {
            quad(rim(i, -half), rim(i + 1, -half), rim(i + 1, half), rim(i, half));
            out.push_back({Point{0, half, 0}, rim(i, half), rim(i + 1, half)});
            out.push_back({Point{0, -half, 0}, rim(i + 1, -half), rim(i, -half)});
        }
    } else if (primitive.shape == CollisionPrimitive::sphere || primitive.shape == CollisionPrimitive::ellipsoid) {
        // A sphere's one radius, or an ellipsoid's three (a walker's feet).
        const bool sphere = primitive.shape == CollisionPrimitive::sphere;
        const float rx = s[0], ry = sphere ? s[0] : s[1], rz = sphere ? s[0] : s[2];
        constexpr int rings = 6, sides = 8;
        const auto at = [&](int ring, int side) {
            const double polar = 3.14159265358979 * ring / rings, around = 2 * 3.14159265358979 * side / sides;
            return Point{float(rx * std::sin(polar) * std::cos(around)), float(ry * std::cos(polar)),
                         float(rz * std::sin(polar) * std::sin(around))};
        };
        for (int ring = 0; ring < rings; ++ring) {
            for (int side = 0; side < sides; ++side) {
                quad(at(ring, side), at(ring + 1, side), at(ring + 1, side + 1), at(ring, side + 1));
            }
        }
    }
    return out;
}

} // namespace

CollisionUse collision_use(const OdfClass& resolved) {
    CollisionUse use;
    const auto collect = [&](std::string_view key, std::optional<std::vector<std::string>>& names) {
        for (const auto& [hash, value] : resolved.properties) {
            if (hash == odf_hash(key)) {
                if (!names) {
                    names.emplace();
                }
                names->push_back(lowercase(value));
            }
        }
    };
    collect("SoldierCollision", use.soldiers);
    collect("OrdnanceCollision", use.ordnance);
    collect("VehicleCollision", use.vehicles);
    std::optional<std::vector<std::string>> only;
    collect("VehicleCollisionOnly", only);
    use.vehicles_only = only.value_or(std::vector<std::string>{});
    return use;
}

std::vector<CollisionTriangle> model_collision(const AssetLibrary& library, std::string_view model,
                                               const CollisionUse& use) {
    std::vector<CollisionTriangle> out;
    const auto listed = [](const std::optional<std::vector<std::string>>& names, const std::string& name) {
        return std::find(names->begin(), names->end(), name) != names->end();
    };
    const Skeleton skeleton = library.read_skeleton_of(model);
    const UcfbNode* coll = library.collision_mesh(model);
    const std::optional<CollisionMesh> read = coll ? std::optional(read_collision_mesh(*coll)) : std::nullopt;
    // What the class lists; else the mesh's MASK; else everything.
    const auto meets = [&](const std::optional<std::vector<std::string>>& names, uint8_t bits) {
        if (names) return listed(names, "collisionmesh");
        return !read || !read->mask || (*read->mask & bits) != 0;
    };
    // VehicleCollisionOnly: vehicles and nothing else.
    const auto vehicles_only = [&](const std::string& name) {
        return std::find(use.vehicles_only.begin(), use.vehicles_only.end(), name) != use.vehicles_only.end();
    };
    const bool mesh_only = vehicles_only("collisionmesh");
    const bool mesh_soldiers = !mesh_only && meets(use.soldiers, collision_mask_soldier);
    const bool mesh_ordnance = !mesh_only && meets(use.ordnance, collision_mask_ordnance);
    const bool mesh_vehicles = mesh_only || meets(use.vehicles, collision_mask_vehicle | collision_mask_flyer);
    if (read && (mesh_soldiers || mesh_ordnance || mesh_vehicles)) {
        const CollisionMesh& mesh = *read;
        const Transform bone = skeleton.model_transform(mesh.bone);
        for (const auto& t : mesh.triangles) {
            out.push_back({bone.apply(mesh.vertices[t[0]]), bone.apply(mesh.vertices[t[1]]),
                           bone.apply(mesh.vertices[t[2]]), mesh_soldiers, mesh_ordnance, mesh_vehicles});
        }
    }
    if (const UcfbNode* prim = library.collision_primitives(model)) {
        for (const CollisionPrimitive& primitive : read_collision_primitives(*prim).primitives) {
            const std::string name = lowercase(primitive.name);
            const bool only = vehicles_only(name);
            const bool soldiers = !only && (use.soldiers ? listed(use.soldiers, name) : primitive.stops('s'));
            const bool ordnance = !only && (use.ordnance ? listed(use.ordnance, name) : primitive.stops('o'));
            const bool vehicles = only || (use.vehicles ? listed(use.vehicles, name) : primitive.stops('v'));
            if (!soldiers && !ordnance && !vehicles) {
                continue;
            }
            const Transform place = primitive.transform.then(skeleton.model_transform(primitive.parent));
            for (const auto& t : tessellate(primitive)) {
                out.push_back({place.apply(t[0]), place.apply(t[1]), place.apply(t[2]), soldiers, ordnance, vehicles});
            }
        }
    }
    return out;
}

std::vector<CollisionTriangle> drawn_walls(const AssetLibrary& library, std::string_view model) {
    std::vector<CollisionTriangle> out;
    const UcfbNode* modl = library.model(model);
    if (modl == nullptr) {
        return out;
    }
    const Model drawn = read_model(*modl);
    const Skeleton skeleton = library.read_skeleton_of(drawn.name);
    // Light, glow and moving surfaces (beams, screens, energy) aren't walls.
    constexpr uint32_t not_solid =
        material_glow | material_additive | material_scrolling | material_energy | material_animated;
    for (const ModelSegment& segment : drawn.segments) {
        if ((segment.flags & not_solid) != 0 || !segment.vertex_bones.empty()) {
            continue;
        }
        const Transform bone = skeleton.model_transform(segment.bone);
        for (size_t i = 0; i + 2 < segment.triangles.size(); i += 3) {
            const Point a = bone.apply(segment.positions[segment.triangles[i]]);
            const Point b = bone.apply(segment.positions[segment.triangles[i + 1]]);
            const Point c = bone.apply(segment.positions[segment.triangles[i + 2]]);
            const double ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
            const double vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
            const double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            const double length = std::sqrt(nx * nx + ny * ny + nz * nz);
            // Steeper than 60 degrees: walls, not floors, ramps or ceilings.
            if (length < 1e-6 || std::abs(ny) / length > 0.5) {
                continue;
            }
            // Both ways round: met from either side.
            out.push_back({a, b, c, true, false, false});
            out.push_back({a, c, b, true, false, false});
        }
    }
    return out;
}

std::vector<std::string> wheel_materials(const AssetLibrary& library, std::string_view model_name,
                                         std::string_view node) {
    std::vector<std::string> out;
    const UcfbNode* modl = library.model(model_name);
    if (modl == nullptr || node.empty()) {
        return out;
    }
    const Model model = read_model(*modl);
    const Skeleton skeleton = library.read_skeleton_of(model.name);
    const std::string want = lowercase(node);
    int bone_index = -1;
    for (size_t i = 0; i < skeleton.bones.size(); ++i) {
        if (lowercase(skeleton.bones[i].name) == want) bone_index = int(i);
    }
    // As export_model names them.
    const auto material = [](const ModelSegment& s) {
        return s.textures[0].empty() ? std::string("untextured") : lowercase(s.textures[0]);
    };
    std::vector<std::string> all;  // every drawn segment's, in order, once each
    std::map<std::string, size_t> triangles;
    for (const ModelSegment& segment : model.segments) {
        if (segment.positions.empty() || segment.triangles.empty()) {
            continue;
        }
        const std::string name = material(segment);
        triangles[name] += segment.triangles.size();
        if (std::find(all.begin(), all.end(), name) == all.end()) all.push_back(name);
        bool on = lowercase(segment.bone) == want;
        if (!on && bone_index >= 0 && !segment.vertex_bones.empty() && !segment.bone_map.empty()) {
            on = std::all_of(segment.vertex_bones.begin(), segment.vertex_bones.end(), [&](uint8_t b) {
                return b < segment.bone_map.size() && int(segment.bone_map[b]) == bone_index;
            });
        }
        if (on && std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
    }
    if (!out.empty()) {
        return out;
    }
    // Its primary texture: the one most of it is drawn with (its body's; the
    // snail tank's tread segment comes first).
    std::string primary;
    for (const std::string& name : all) {
        if (name != "untextured" && (primary.empty() || triangles[name] > triangles[primary])) primary = name;
    }
    // By name: words split at underscores, a trailing "s" dropped.
    const auto words = [](const std::string& text) {
        std::set<std::string> found;
        size_t start = 0;
        while (start <= text.size()) {
            const size_t end = std::min(text.find('_', start), text.size());
            std::string word = text.substr(start, end - start);
            if (word.size() > 1 && word.back() == 's') word.pop_back();
            if (!word.empty()) found.insert(word);
            start = end + 1;
        }
        return found;
    };
    const std::set<std::string> node_words = words(want);
    const auto shared = [&](const std::string& texture) {
        int n = 0;
        for (const std::string& w : words(texture)) n += node_words.count(w) ? 1 : 0;
        return n;
    };
    const int baseline = primary.empty() ? 0 : shared(primary);
    int best = baseline;
    std::string pick;
    bool tied = false;
    for (const std::string& texture : all) {
        if (texture == primary || texture == "untextured") continue;
        const int n = shared(texture);
        if (n > best) {
            best = n;
            pick = texture;
            tied = false;
        } else if (n == best && n > baseline) {
            tied = true;
        }
    }
    if (!pick.empty() && !tied) out.push_back(pick);
    return out;
}

bool export_texture(const AssetLibrary& library, std::string_view name, const std::filesystem::path& path) {
    const UcfbNode* tex = library.texture(name);
    if (tex == nullptr) {
        return false;
    }
    const std::optional<swg::ImageRgba> image = read_texture(*tex);
    if (!image) {
        return false;
    }
    std::filesystem::create_directories(path.parent_path());
    swg::write_png(path, *image);
    return true;
}

const UcfbNode* AssetLibrary::animation_bank(std::string_view name) const {
    const auto it = banks_.find(lowercase(name));
    return it == banks_.end() ? nullptr : it->second;
}

namespace {

// A stored 3x3 rotation (columns) as a quaternion.
Quat matrix_quat(const std::array<float, 9>& c) {
    // m[row][col] = c[col * 3 + row]
    const auto m = [&](int row, int col) { return c[size_t(col * 3 + row)]; };
    const float trace = m(0, 0) + m(1, 1) + m(2, 2);
    Quat q;
    if (trace > 0) {
        const float s = std::sqrt(trace + 1) * 2;
        q = {s / 4, (m(2, 1) - m(1, 2)) / s, (m(0, 2) - m(2, 0)) / s, (m(1, 0) - m(0, 1)) / s};
    } else if (m(0, 0) > m(1, 1) && m(0, 0) > m(2, 2)) {
        const float s = std::sqrt(1 + m(0, 0) - m(1, 1) - m(2, 2)) * 2;
        q = {(m(2, 1) - m(1, 2)) / s, s / 4, (m(0, 1) + m(1, 0)) / s, (m(0, 2) + m(2, 0)) / s};
    } else if (m(1, 1) > m(2, 2)) {
        const float s = std::sqrt(1 + m(1, 1) - m(0, 0) - m(2, 2)) * 2;
        q = {(m(0, 2) - m(2, 0)) / s, (m(0, 1) + m(1, 0)) / s, s / 4, (m(1, 2) + m(2, 1)) / s};
    } else {
        const float s = std::sqrt(1 + m(2, 2) - m(0, 0) - m(1, 1)) * 2;
        q = {(m(1, 0) - m(0, 1)) / s, (m(0, 2) + m(2, 0)) / s, (m(1, 2) + m(2, 1)) / s, s / 4};
    }
    return normalized(q);
}

} // namespace

AnimationSkeleton model_animation_skeleton(const AssetLibrary& library, std::string_view name) {
    const UcfbNode* modl = library.model(name);
    if (modl == nullptr) {
        throw std::runtime_error("no model " + std::string(name));
    }
    const Model model = read_model(*modl);
    AnimationSkeleton out;
    const Skeleton skeleton = library.read_skeleton_of(model.name);  // as export_model writes it
    // Parents first: a bone once its parent is in (or it has none here).
    std::vector<bool> done(skeleton.bones.size(), false);
    for (bool added = true; added;) {
        added = false;
        for (size_t i = 0; i < skeleton.bones.size(); ++i) {
            const ModelBone& bone = skeleton.bones[i];
            if (done[i]) {
                continue;
            }
            const bool has_parent =
                std::any_of(skeleton.bones.begin(), skeleton.bones.end(),
                            [&](const ModelBone& b) { return lowercase(b.name) == lowercase(bone.parent); });
            const uint32_t parent_hash = has_parent ? name_hash(bone.parent) : 0;
            if (parent_hash != 0 && out.find(parent_hash) < 0) {
                continue;
            }
            out.joints.push_back({name_hash(bone.name), parent_hash, matrix_quat(bone.rotation),
                                  Vec3{bone.position[0], bone.position[1], bone.position[2]}});
            done[i] = true;
            added = true;
        }
    }
    return out;
}

namespace {

// A skeleton's world pose at `frame` of `clip` (its rest pose without one):
// the clip's turns, its translations where it has them, but the whole
// body's (dummyroot: the game moves the body); each bone's world turn into
// `rotation`, its place into `position`.
void pose_of(const AnimationSkeleton& skeleton, const Animation* clip, uint32_t frame, std::vector<Quat>& rotation,
             std::vector<Vec3>& position) {
    rotation.assign(skeleton.joints.size(), Quat{});
    position.assign(skeleton.joints.size(), Vec3{});
    for (size_t i = 0; i < skeleton.joints.size(); ++i) {
        const AnimationJoint& joint = skeleton.joints[i];
        const int parent = joint.parent_hash == 0 ? -1 : skeleton.find(joint.parent_hash);
        Quat local_rotation = joint.rotation;
        Vec3 local_translation = joint.translation;
        if (const AnimationTrack* t = clip != nullptr ? clip->track(joint.hash) : nullptr) {
            if (!t->rotations.empty()) {
                local_rotation = t->rotations[std::min<size_t>(frame, t->rotations.size() - 1)];
            }
            if (!t->translations.empty() && joint.hash != name_hash("dummyroot")) {
                local_translation = t->translations[std::min<size_t>(frame, t->translations.size() - 1)];
            }
        }
        const Quat parent_rotation = parent < 0 ? Quat{} : rotation[size_t(parent)];
        const Vec3 parent_position = parent < 0 ? Vec3{} : position[size_t(parent)];
        rotation[i] = normalized(parent_rotation * local_rotation);
        position[i] = parent_position + rotate(parent_rotation, local_translation);
    }
}

// A skeleton's bone's rest height (world), or nothing without it.
std::optional<float> rest_height(const AnimationSkeleton& skeleton, uint32_t bone) {
    const int i = skeleton.find(bone);
    if (i < 0) {
        return std::nullopt;
    }
    std::vector<Quat> rotation;
    std::vector<Vec3> position;
    pose_of(skeleton, nullptr, 0, rotation, position);
    return position[size_t(i)].y;
}

// The lowest of a pose's feet (ankles and toes), or nothing without them.
std::optional<float> lowest_foot(const AnimationSkeleton& skeleton, const std::vector<Vec3>& position) {
    std::optional<float> low;
    for (const char* bone : {"bone_l_foot", "bone_r_foot", "bone_l_toe", "bone_r_toe"}) {
        if (const int i = skeleton.find(name_hash(bone)); i >= 0) {
            low = low ? std::min(*low, position[size_t(i)].y) : position[size_t(i)].y;
        }
    }
    return low;
}

} // namespace

float hip_height_ratio(const AnimationSkeleton& body, const AnimationSkeleton& source) {
    const std::optional<float> b = rest_height(body, name_hash("bone_l_thigh"));
    const std::optional<float> s = rest_height(source, name_hash("bone_l_thigh"));
    return b && s && *b > 0 && *s > 0 ? *b / *s : 1.0f;
}

Animation fit_clip_to_body(const AnimationSkeleton& body, const AnimationSkeleton& source, const Animation& clip,
                           const Animation* plant) {
    const float scale = hip_height_ratio(body, source);
    const uint32_t root_hash = name_hash("bone_root");
    static const std::set<uint32_t> moving = {name_hash("bone_root"), name_hash("dummyroot"), name_hash("hp_weapons")};
    Animation out = clip;
    for (AnimationTrack& track : out.tracks) {
        const int b = body.find(track.bone_hash);
        const int s = source.find(track.bone_hash);
        if (!moving.contains(track.bone_hash) || b < 0 || track.translations.empty()) {
            track.translations.clear();
            continue;
        }
        const Vec3 body_rest = body.joints[size_t(b)].translation;
        const Vec3 source_rest = s >= 0 ? source.joints[size_t(s)].translation : track.translations.front();
        for (Vec3& t : track.translations) {
            t = body_rest + (t - source_rest) * scale;
        }
    }
    const int root = body.find(root_hash);
    if (plant == nullptr || plant->frame_count == 0 || out.frame_count == 0 || root < 0) {
        return out;
    }
    // Feet on the floor: the hips raised or lowered, frame by frame, so the
    // body's lowest foot stands as far over its rest height as the human's
    // over its (times the hip ratio: a jump as much lower). Its legs' own
    // bends differ from the human's (a Gungan's long feet, a Gamorrean's
    // short thighs): moved only as far as the human's hips, they stood in
    // the floor or over it.
    std::vector<Quat> rotation;
    std::vector<Vec3> position;
    pose_of(body, nullptr, 0, rotation, position);
    const std::optional<float> body_floor = lowest_foot(body, position);
    pose_of(source, nullptr, 0, rotation, position);
    const std::optional<float> source_floor = lowest_foot(source, position);
    if (!body_floor || !source_floor) {
        return out;
    }
    AnimationTrack* hips = nullptr;
    for (AnimationTrack& track : out.tracks) {
        if (track.bone_hash == root_hash) hips = &track;
    }
    if (hips == nullptr) {
        out.tracks.push_back({root_hash, {}, {}});
        hips = &out.tracks.back();
    }
    if (hips->translations.empty()) {
        hips->translations.assign(out.frame_count, body.joints[size_t(root)].translation);
    }
    const int parent = body.find(body.joints[size_t(root)].parent_hash);
    for (uint32_t f = 0; f < out.frame_count; ++f) {
        const uint32_t g = out.frame_count < 2 ? 0
                                                : uint32_t(std::lround(float(f) * float(plant->frame_count - 1) /
                                                                       float(out.frame_count - 1)));
        pose_of(source, plant, g, rotation, position);
        const float wanted = *body_floor + (*lowest_foot(source, position) - *source_floor) * scale;
        pose_of(body, &out, f, rotation, position);
        const float lift = wanted - *lowest_foot(body, position);
        const Quat parent_rotation = parent < 0 ? Quat{} : rotation[size_t(parent)];
        Vec3& t = hips->translations[std::min<size_t>(f, hips->translations.size() - 1)];
        t = t + rotate(conjugate(parent_rotation), Vec3{0, lift, 0});
    }
    return out;
}

ModelExport export_model(const AssetLibrary& library, std::string_view name, const std::filesystem::path& model_dir,
                         const std::filesystem::path& texture_dir, std::set<std::string>& textures_written,
                         const std::vector<ModelClip>& clips,
                         const std::map<std::string, std::string>& bone_rename,
                         std::string_view out_name, std::string_view override_texture,
                         const std::vector<ModelBone>& extra_bones, bool sweep_solids) {
    const UcfbNode* modl = library.model(name);
    if (modl == nullptr) {
        throw std::runtime_error("no model " + std::string(name));
    }
    const Model model = read_model(*modl);
    // The primary texture (its first textured segment's), which an override replaces.
    std::string primary_texture;
    for (const ModelSegment& segment : model.segments) {
        if (!segment.textures[0].empty()) {
            primary_texture = lowercase(segment.textures[0]);
            break;
        }
    }
    Skeleton skeleton = library.read_skeleton_of(model.name);

    ModelExport result;
    swg::Gltf gltf;
    // With clips, a mesh per bone (segments left in their bone's space);
    // without, one mesh (index 0 here) in model space.
    const bool animated = !clips.empty() && !skeleton.bones.empty();
    // A flyer's landed pose (ModelExport::landed): its takeoff clip's first
    // frame, each bone's world turn and place (pose_of keeps dummyroot's
    // place, as vehicles.gd's hold_root does).
    const ModelClip* takeoff = nullptr;
    for (const ModelClip& clip : clips) {
        if (clip.name == "takeoff" || clip.name == "2e85b141") takeoff = &clip;
    }
    AnimationSkeleton landed_skeleton;
    std::vector<Quat> landed_rotation;
    std::vector<Vec3> landed_position;
    if (animated && takeoff != nullptr && takeoff->animation.frame_count > 0) {
        landed_skeleton = model_animation_skeleton(library, name);
        pose_of(landed_skeleton, &takeoff->animation, 0, landed_rotation, landed_position);
        result.landed = !landed_skeleton.joints.empty();
    }
    // A vertex where the landed pose puts it: `local` in its bone's space
    // (a skinned vertex's, or a segment's on a bone's node), else `bind`
    // (a segment left in model space doesn't move).
    const auto mark_landed = [&](const std::string* bone, const std::array<float, 3>& local,
                                 const std::array<float, 3>& bind) {
        if (!result.landed) return;
        Vec3 p{bind[0], bind[1], bind[2]};
        if (bone != nullptr) {
            if (const int j = landed_skeleton.find(name_hash(*bone)); j >= 0) {
                p = landed_position[size_t(j)] + rotate(landed_rotation[size_t(j)], Vec3{local[0], local[1], local[2]});
            }
        }
        const float at[3] = {p.x, p.y, p.z};
        for (size_t k = 0; k < 3; ++k) {
            result.landed_min[k] = std::min(result.landed_min[k], at[k]);
            result.landed_max[k] = std::max(result.landed_max[k], at[k]);
        }
    };
    // A walker's steps (`sweep_solids`, bf2tool export-vehicle's walkers):
    // its rest pose and each of its clips' (but its fall, death*), a dozen
    // poses to a clip; its solid triangles are every one of those poses'
    // (the owner, 2026-12-30: "lets handle speedersm tanks walkers bots and
    // creatures then": its Solid boxes stand where its legs go in any step).
    std::vector<std::pair<std::vector<Quat>, std::vector<Vec3>>> sweep;
    if (animated && sweep_solids && !result.landed) {
        if (landed_skeleton.joints.empty()) landed_skeleton = model_animation_skeleton(library, name);
        if (!landed_skeleton.joints.empty()) {
            sweep.emplace_back();
            pose_of(landed_skeleton, nullptr, 0, sweep.back().first, sweep.back().second);
            for (const ModelClip& clip : clips) {
                const uint32_t frames = clip.animation.frame_count;
                if (clip.name.starts_with("death") || frames == 0) continue;
                const uint32_t step = std::max<uint32_t>(1, frames / 12);
                for (uint32_t f = 0; f < frames; f += step) {
                    sweep.emplace_back();
                    pose_of(landed_skeleton, &clip.animation, f, sweep.back().first, sweep.back().second);
                }
            }
        }
    }
    // A vertex's place in one of those poses, as mark_landed finds it.
    const auto swept_point = [&](size_t pose, const std::string* bone, const std::array<float, 3>& local,
                                 const std::array<float, 3>& bind) {
        Vec3 p{bind[0], bind[1], bind[2]};
        if (bone != nullptr) {
            if (const int j = landed_skeleton.find(name_hash(*bone)); j >= 0) {
                const Vec3 at{local[0], local[1], local[2]};
                p = sweep[pose].second[size_t(j)] + rotate(sweep[pose].first[size_t(j)], at);
            }
        }
        return std::array<float, 3>{p.x, p.y, p.z};
    };
    // The triangles drawn as it stands landed (ModelExport::solid_triangles):
    // its landed pose's, else (no clips) its model's own. A vertex's place
    // there, as mark_landed finds it. (A walker's: its steps', above.)
    const bool keep_solid = result.landed || !animated || !sweep.empty();
    const auto solid_point = [&](const std::string* bone, const std::array<float, 3>& local,
                                 const std::array<float, 3>& bind) {
        Vec3 p{bind[0], bind[1], bind[2]};
        if (result.landed && bone != nullptr) {
            if (const int j = landed_skeleton.find(name_hash(*bone)); j >= 0) {
                p = landed_position[size_t(j)] + rotate(landed_rotation[size_t(j)], Vec3{local[0], local[1], local[2]});
            }
        }
        return std::array<float, 3>{p.x, p.y, p.z};
    };
    std::map<std::string, swg::Gltf::Mesh> bone_meshes;  // bone -> its segments
    swg::Gltf::Mesh mesh{lowercase(name), {}};
    swg::Gltf::Mesh skinned_mesh{lowercase(name) + "_skinned", {}};  // animated: skinned segments
    std::map<std::string, int> images;  // texture name -> image index
    const std::filesystem::path relative_textures = std::filesystem::relative(texture_dir, model_dir);
    for (const ModelSegment& segment : model.segments) {
        if (segment.positions.empty() || segment.triangles.empty()) {
            ++result.skipped;
            continue;
        }
        // A skinned segment's vertices each into model space through their
        // own bone (its bind pose; animated, the skin moves them from there).
        const bool skinned = !segment.vertex_bones.empty() && !segment.bone_map.empty() && !skeleton.bones.empty();
        std::vector<std::array<uint16_t, 4>> joints;
        // Into model space through the segment's bone (unless it gets a
        // node of its own). Battlefront's coordinates are the game's, as they
        // stand (model.h).
        const bool on_node = !skinned && animated &&
                             std::any_of(skeleton.bones.begin(), skeleton.bones.end(),
                                         [&](const ModelBone& b) { return b.name == segment.bone; });
        const Transform segment_bone = on_node || skinned ? Transform{} : skeleton.model_transform(segment.bone);
        std::vector<Vec3> positions, normals;
        std::vector<std::array<float, 3>> solid;  // (keep_solid: solid_point's)
        std::vector<std::vector<std::array<float, 3>>> swept(sweep.size());  // (each of a walker's poses')
        for (size_t i = 0; i < segment.positions.size(); ++i) {
            Transform bone = segment_bone;
            const std::string* moved_by = on_node ? &segment.bone : nullptr;  // (landed: mark_landed)
            if (skinned) {
                const size_t mapped = segment.vertex_bones[i] < segment.bone_map.size()
                                          ? segment.bone_map[segment.vertex_bones[i]]
                                          : 0;
                const size_t joint = mapped < skeleton.bones.size() ? mapped : 0;
                bone = skeleton.model_transform(skeleton.bones[joint].name);
                joints.push_back({uint16_t(joint), 0, 0, 0});
                moved_by = &skeleton.bones[joint].name;
            }
            const Transform turn{bone.rotation, {0, 0, 0}};
            const auto p = bone.apply(segment.positions[i]);
            mark_landed(animated ? moved_by : nullptr, segment.positions[i], p);
            if (keep_solid && sweep.empty()) {
                solid.push_back(solid_point(animated ? moved_by : nullptr, segment.positions[i], p));
            }
            for (size_t q = 0; q < sweep.size(); ++q) {
                swept[q].push_back(swept_point(q, moved_by, segment.positions[i], p));
            }
            const auto n = turn.apply(segment.normals[i]);
            positions.push_back({p[0], p[1], p[2]});
            normals.push_back({n[0], n[1], n[2]});
            for (size_t k = 0; k < 3; ++k) {
                result.min[k] = std::min(result.min[k], float(p[k]));
                result.max[k] = std::max(result.max[k], float(p[k]));
            }
        }
        const std::vector<uint32_t>& triangles = segment.triangles;
        if (keep_solid && !(segment.flags & material_glow)) {  // (not an engine's glow)
            for (size_t q = 0; q < std::max<size_t>(1, sweep.size()); ++q) {
                const std::vector<std::array<float, 3>>& at = sweep.empty() ? solid : swept[q];
                for (size_t k = 0; k + 2 < triangles.size(); k += 3) {
                    if (triangles[k] < at.size() && triangles[k + 1] < at.size() && triangles[k + 2] < at.size()) {
                        result.solid_triangles.push_back(
                            {at[triangles[k]], at[triangles[k + 1]], at[triangles[k + 2]]});
                    }
                }
            }
        }

        swg::Gltf::Primitive primitive;
        primitive.attributes["POSITION"] = gltf.add_vec3(positions, true);
        primitive.attributes["NORMAL"] = gltf.add_vec3(normals, false);
        primitive.attributes["TEXCOORD_0"] = gltf.add_vec2(segment.uvs);
        if (!segment.colors.empty()) {
            std::vector<std::array<float, 4>> colors;
            for (const auto& c : segment.colors) {
                colors.push_back({c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f, c[3] / 255.0f});
            }
            primitive.attributes["COLOR_0"] = gltf.add_vec4(colors);
        }
        primitive.indices = gltf.add_indices(triangles);
        const bool skin_it = skinned && animated;
        if (skin_it) {
            primitive.attributes["JOINTS_0"] = gltf.add_joints(joints);
            primitive.attributes["WEIGHTS_0"] =
                gltf.add_vec4(std::vector<std::array<float, 4>>(joints.size(), {1, 0, 0, 0}));
        }

        swg::Gltf::Material material;
        material.name = segment.textures[0].empty() ? "untextured" : lowercase(segment.textures[0]);
        if (!segment.textures[0].empty()) {
            std::string texture = lowercase(segment.textures[0]);
            if (!override_texture.empty() && texture == primary_texture) {
                texture = lowercase(override_texture);
                material.name = texture;
            }
            if (!textures_written.contains(texture)) {
                if (export_texture(library, texture, texture_dir / (texture + ".png"))) {
                    textures_written.insert(texture);
                } else {
                    result.missing_textures.push_back(texture);
                }
            }
            if (textures_written.contains(texture)) {
                const auto [it, added] = images.try_emplace(texture, int(gltf.images.size()));
                if (added) {
                    gltf.images.push_back((relative_textures / (texture + ".png")).generic_string());
                }
                material.texture = it->second;
            }
        }
        for (size_t i = 0; i < 4; ++i) {
            material.color[i] = segment.diffuse[i] / 255.0f;
        }
        material.alpha_mode = segment.flags & material_transparent ? "BLEND"
                              : segment.flags & material_hardedged ? "MASK"
                                                                   : "OPAQUE";
        material.double_sided = segment.flags & material_doublesided;
        // Glowing parts are full bright; baked lighting replaces the engine's.
        material.unlit = (segment.flags & material_glow) || segment.baked_lighting;
        primitive.material = int(gltf.materials.size());
        gltf.materials.push_back(material);
        (skin_it ? skinned_mesh : on_node ? bone_meshes[segment.bone] : mesh).primitives.push_back(primitive);
        ++result.segments;
    }
    if (result.segments == 0) {
        throw std::runtime_error("model " + std::string(name) + " has no readable segments");
    }
    // The root node: the model, holding what isn't on a bone.
    swg::Gltf::Node node;
    node.name = lowercase(name);
    if (!mesh.primitives.empty()) {
        node.mesh = int(gltf.meshes.size());
        gltf.meshes.push_back(mesh);
    }
    gltf.nodes.push_back(node);
    gltf.scene_nodes = {0};
    if (!animated) {
        // Without clips, the bones `bone_rename` names (a weapon's hp_fire)
        // as empty nodes under the root, where they sit in model space and
        // turned as they are (a lightsaber's blade runs along its
        // hardpoint's z), mirrored as the mesh is (x negated).
        for (const ModelBone& bone : skeleton.bones) {
            const auto r = bone_rename.find(lowercase(bone.name));
            if (r == bone_rename.end()) continue;
            const Transform t = skeleton.model_transform(bone.name);
            const auto& p = t.position;
            swg::Gltf::Node point;
            point.name = r->second;
            point.translation = Vec3{-p[0], p[1], p[2]};
            const Quat q = matrix_quat(t.rotation);
            point.rotation = Quat{q.w, q.x, -q.y, -q.z};
            gltf.nodes[0].children.push_back(int(gltf.nodes.size()));
            gltf.nodes.push_back(point);
        }
    }
    if (animated) {
        if (!bone_rename.empty()) {
            const auto is_weapon = [](const ModelBone& b) { return lowercase(b.name) == "hp_weapons"; };
            const bool has_weapon = std::any_of(skeleton.bones.begin(), skeleton.bones.end(), is_weapon) ||
                                    std::any_of(extra_bones.begin(), extra_bones.end(), is_weapon);
            if (!has_weapon) {
                const auto hand = std::find_if(skeleton.bones.begin(), skeleton.bones.end(),
                                               [](const ModelBone& b) { return lowercase(b.name) == "bone_r_hand"; });
                if (hand != skeleton.bones.end()) {
                    skeleton.bones.push_back(ModelBone{.name = "hp_weapons",
                                                       .parent = hand->name,
                                                       .rotation = {1, 0, 0, 0, 1, 0, 0, 0, 1},
                                                       .position = {-0.142f, -0.008f, 0.109f}});
                }
            }
        }
        skeleton.bones.insert(skeleton.bones.end(), extra_bones.begin(), extra_bones.end());
        // A node per bone, under its parent (or the root), at its rest
        // transform; in the vertices' space.
        std::map<std::string, int> bone_nodes;
        for (const ModelBone& bone : skeleton.bones) {
            swg::Gltf::Node b;
            b.name = lowercase(bone.name);
            if (const auto r = bone_rename.find(b.name); r != bone_rename.end()) {
                b.name = r->second;
            }
            b.translation = Vec3{bone.position[0], bone.position[1], bone.position[2]};
            b.rotation = matrix_quat(bone.rotation);
            if (const auto it = bone_meshes.find(bone.name); it != bone_meshes.end()) {
                it->second.name = b.name;
                b.mesh = int(gltf.meshes.size());
                gltf.meshes.push_back(it->second);
            }
            bone_nodes[bone.name] = int(gltf.nodes.size());
            gltf.nodes.push_back(b);
        }
        for (const ModelBone& bone : skeleton.bones) {
            const auto parent = bone_nodes.find(bone.parent);
            gltf.nodes[size_t(parent == bone_nodes.end() ? 0 : parent->second)].children.push_back(
                bone_nodes[bone.name]);
        }
        // Skinned segments: one mesh on a node of its own, skinned by every
        // bone (joint i is skeleton bone i), bound where the bones rest.
        if (!skinned_mesh.primitives.empty()) {
            swg::Gltf::Skin skin;
            std::vector<Mat4> inverse_binds;
            for (const ModelBone& bone : skeleton.bones) {
                skin.joints.push_back(bone_nodes[bone.name]);
                const Transform bind = skeleton.model_transform(bone.name);
                const Mat4 global = Mat4::from_rotation_translation(
                    matrix_quat(bind.rotation), Vec3{bind.position[0], bind.position[1], bind.position[2]});
                inverse_binds.push_back(global.inverse_rigid());
            }
            skin.inverse_bind_matrices = gltf.add_matrices(inverse_binds);
            gltf.skins.push_back(std::move(skin));
            swg::Gltf::Node skinned_node;
            skinned_node.name = skinned_mesh.name;
            skinned_node.mesh = int(gltf.meshes.size());
            skinned_node.skin = int(gltf.skins.size()) - 1;
            gltf.meshes.push_back(skinned_mesh);
            gltf.nodes[0].children.push_back(int(gltf.nodes.size()));
            gltf.nodes.push_back(skinned_node);
        }
        // Each clip's tracks on the bones they name (by name_hash).
        for (const ModelClip& clip : clips) {
            std::vector<float> times;
            for (uint32_t f = 0; f < clip.animation.frame_count; ++f) {
                times.push_back(float(f) / animation_fps);
            }
            if (times.empty()) {
                continue;
            }
            const int input = gltf.add_scalars(times);
            swg::Gltf::Animation animation{.name = clip.name};
            for (const ModelBone& bone : skeleton.bones) {
                const AnimationTrack* track = clip.animation.track(name_hash(bone.name));
                if (track == nullptr) {
                    continue;
                }
                const int target = bone_nodes[bone.name];
                if (track->rotations.size() == times.size()) {
                    std::vector<std::array<float, 4>> rotations;
                    for (const Quat& r : track->rotations) {
                        rotations.push_back({r.x, r.y, r.z, r.w});
                    }
                    animation.channels.push_back({target, "rotation", input, gltf.add_vec4(rotations, false)});
                }
                if (track->translations.size() == times.size()) {
                    std::vector<Vec3> translations;
                    for (const Vec3& t : track->translations) {
                        translations.push_back(t);
                    }
                    animation.channels.push_back(
                        {target, "translation", input, gltf.add_vec3(translations, false, false)});
                }
            }
            if (!animation.channels.empty()) {
                gltf.animations.push_back(animation);
            }
        }
    }
    std::filesystem::create_directories(model_dir);
    const std::string file_stem = lowercase(out_name.empty() ? name : out_name);
    gltf.write(model_dir / (file_stem + ".gltf"));
    return result;
}

} // namespace swbfo::bf2
