#include "swg/city_export.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <map>
#include <numbers>
#include <optional>
#include <ostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

#include "swg/appearance.h"
#include "swg/appearance_collision.h"
#include "swg/building_export.h"
#include "swg/building_patch.h"
#include "swg/character_export.h"
#include "swg/keyframe_animation.h"
#include "swg/datatable.h"
#include "swg/gltf.h"
#include "swg/gltf_assets.h"
#include "swg/manifest.h"
#include "swg/object_template.h"
#include "swg/particle_export.h"
#include "swg/portal_layout.h"
#include "swg/world_snapshot.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"

namespace swbfo::swg {

namespace {

// A model, exported once and placed wherever its objects stand.
struct Model {
    std::string file;  // relative to the bake's directory, "" if it couldn't be exported
    bool building = false;
    bool creature = false;  // a skeletal appearance: a person's export, standing idle
    bool particles = false;  // a particle effect (.prt): its description, not a model
    AppearanceCollision collision;  // glTF space
    // The first this many of collision.floors are outside floors (a
    // building's cell 0's; all of a model's), which Galaxies collides only
    // with characters outside.
    size_t outside_floors = 0;
    // A prop Galaxies gave no collision extent (a harvester's pipes, a junk
    // pile, a tent): its lowest-detail drawn mesh, as solids facing as drawn.
    // Collides where it's placed outdoors; furniture in a building's rooms
    // stays walked through.
    std::vector<std::array<Vec3, 3>> stand_in;
    std::vector<std::array<Vec3, 3>> rooms;  // a building's rooms' walked floors (every cell but the outside)
    std::vector<std::array<Vec3, 3>> drawn_rooms;  // and their drawn floors
    // Its rooms' shapes (glTF space), and which of them each of those
    // triangles is in (room_terrain_holes' rooms).
    std::vector<RoomShape> room_shapes;
    std::vector<int> room_of, drawn_room_of;
    std::vector<std::array<Vec3, 3>> outside;        // its outside's walked floor
    std::vector<std::array<Vec3, 3>> drawn_outside;  // and its drawn one (steps, porches, roofs)
    // A building's outside as drawn, from shell_least up (bug report 175):
    // what stops anyone over its outside floor's edge walls.
    BuildingShell shell;
    // Its lifts: each elevator cell's floors (one over another).
    std::vector<std::vector<std::array<Vec3, 3>>> lifts;
    // A building's doors: one per doorway that names a door style.
    struct Door {
        std::string style;
        int cell = 0;    // the cell whose link names it (lit by its lights)
        Mat4 transform;  // SWG building space
    };
    std::vector<Door> doors;
    // A patched building's doors (swg/building_patch.h): their models, where
    // they stand in it (SWG building space) and how they slide.
    struct PatchedDoor {
        std::string file;
        Vec3 origin, slide;
        float open_time = 1, close_time = 1, radius = 3;
    };
    std::vector<PatchedDoor> patched_doors;
};

std::string stem_of(const std::string& path) {
    return std::filesystem::path(path).stem().string();
}

// The object's rotation and position in game space: SWG's mirrored in X.
struct Placed {
    float basis[9];  // row-major
    Vec3 position;
    Vec3 apply(Vec3 v) const {
        return {basis[0] * v.x + basis[1] * v.y + basis[2] * v.z + position.x,
                basis[3] * v.x + basis[4] * v.y + basis[5] * v.z + position.y,
                basis[6] * v.x + basis[7] * v.y + basis[8] * v.z + position.z};
    }
};

Placed placed(const SnapshotNode& node) {
    const Mat4 r = Mat4::from_rotation_translation(normalized(node.rotation), {});
    // Mirroring X on both sides: M R M, with M = diag(-1, 1, 1).
    const float sign[3] = {-1, 1, 1};
    Placed p;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            p.basis[row * 3 + column] = r.at(row, column) * sign[row] * sign[column];
        }
    }
    p.position = to_gltf(node.position);
    return p;
}

// The same from a rotation + translation matrix in SWG space.
Placed placed(const Mat4& m) {
    const float sign[3] = {-1, 1, 1};
    Placed p;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            p.basis[row * 3 + column] = m.at(row, column) * sign[row] * sign[column];
        }
    }
    p.position = to_gltf(Vec3{m.at(0, 3), m.at(1, 3), m.at(2, 3)});
    return p;
}

core::Vec3 to_core(Vec3 v) {
    return {v.x, v.y, v.z};
}

// The hub's war terminals, as snapshot objects on the terrain (parent id -1
// marks them), and the terminals its [service]s and [vendor]s name a
// Template for (parent id -2): what Galaxies' servers spawned, which its
// world snapshot doesn't have (Naboo's banks' terminals); and its [place]s
// (parent id -3): any object, as the Legacy's caves and bunkers, which were
// server-spawned too. At their Height where the hub gives one, else on the terrain.
std::vector<SnapshotNode> recruiters(const CityExport& city) {
    std::vector<SnapshotNode> out;
    if (city.hub.empty()) {
        return out;
    }
    const core::Heightfield ground = core::load_bake(city.bake);
    const core::Ini hub = core::Ini::load(city.hub);
    for (const core::Ini::Section& section : hub.sections()) {
        const auto template_name = section.get("Template");
        const bool recruiter = section.name == "recruiter";
        const bool place = section.name == "place";
        if (!(recruiter || place || section.name == "service" || section.name == "vendor") || !template_name) {
            continue;
        }
        std::istringstream fields(section.get("Position").value_or(""));
        double x = 0, z = 0;
        if (!(fields >> x >> z)) {
            throw std::runtime_error(city.hub.string() + ": a [" + section.name + "] needs Position = x z");
        }
        const double yaw = section.number("Yaw", 0) * std::numbers::pi / 180;
        SnapshotNode node;
        node.parent_id = recruiter ? -1 : place ? -3 : -2;
        node.template_name = *template_name;
        node.position = {float(x), float(section.number("Height", ground.height_at(-x, z))), float(z)};
        node.rotation = {float(std::cos(yaw / 2)), 0, float(std::sin(yaw / 2)), 0};
        out.push_back(node);
    }
    return out;
}

// A person (an object template with a skeletal appearance): a dressed body
// (its appearance and what its client data file says it wears) with
// Galaxies' own clips, named walk, idle and sit, in `people_dir`, named by the
// template's file without "shared_"; returns that name. A creature (a bantha,
// a dewback: its own skeleton, whose name its clips are named by) walks,
// stands breathing, and kneels for sit (else lies down: a bantha lies on its
// side, which reads as dead). Throws std::runtime_error if it can't.
// `bounds`, if given: its meshes' bounds in their bind pose.
std::string export_person(TreLibrary& library, ObjectTemplates& templates, const std::string& look,
                          const std::filesystem::path& people_dir, std::ostream& log,
                          CharacterBounds* bounds = nullptr,
                          const HubClipProvider& extra_clips = {}) {
    const SharedObjectTemplate& shared = templates.shared(look);
    if (!shared.appearance.ends_with(".sat")) {
        throw std::runtime_error("no skeletal appearance (" + shared.appearance + ")");
    }
    CharacterExport request;
    request.name = std::filesystem::path(look).stem().string();
    if (request.name.starts_with("shared_")) {
        request.name = request.name.substr(7);
    }
    request.appearances = {shared.appearance};
    if (!shared.client_data.empty() && library.contains(shared.client_data)) {
        request.meshes = client_data_wearables(library.read(shared.client_data));
    }
    // A woman walks as one (hum_f.sat, twk_f.sat, ...).
    const std::string body = std::filesystem::path(shared.appearance).stem().string();
    const bool female = body.ends_with("_f");
    const Skeleton skeleton = load_appearance_skeleton(library, shared.appearance);
    const SkeletalAppearance appearance = parse_skeletal_appearance(library.read(shared.appearance));
    const std::string kind =
        appearance.skeletons.empty() ? "all_b" : std::filesystem::path(appearance.skeletons[0].path).stem().string();
    const std::string clip_prefix = "appearance/animation/" + kind;
    const auto first_existing = [&](std::initializer_list<std::string> candidates) -> std::string {
        for (const std::string& p : candidates) {
            if (library.contains(p)) return p;
        }
        return {};
    };
    std::vector<std::pair<std::string, std::string>> clips = {
        {"walk", clip_prefix + (female ? "_loc_walk_female.ans" : "_loc_walk_male.ans")},
        {"idle", clip_prefix + "_idl_standing_idle1.ans"},
        {"sit", clip_prefix + "_idl_sitting_chair_idle.ans"},
        // Lying dead (a hub [npc]'s Pose = dead: a quest's body).
        {"dead", clip_prefix + "_npc_death_pose_1.ans"},
    };
    if (kind != "all_b") {  // a creature
        // Where a skeleton names its clips its own way (a droideka's
        // cbt_attack_ranged, a mouse droid's loc_move_fast), the first of its
        // clips with every one of `words` in its name after the prefix.
        static std::vector<std::string> animations;  // every .ans in the archives, once
        if (animations.empty()) {
            for (const std::string& p : library.paths()) {
                if (p.starts_with("appearance/animation/") && p.ends_with(".ans")) animations.push_back(p);
            }
            std::sort(animations.begin(), animations.end());
        }
        const auto named = [&](std::initializer_list<std::string_view> words) -> std::string {
            const std::string start = clip_prefix + "_";
            for (auto it = std::lower_bound(animations.begin(), animations.end(), start);
                 it != animations.end() && it->starts_with(start); ++it) {
                const std::string_view rest = std::string_view(*it).substr(start.size());
                if (std::all_of(words.begin(), words.end(), [&](std::string_view w) { return rest.find(w) != rest.npos; })) {
                    return *it;
                }
            }
            return {};
        };
        const auto either = [](std::string a, const std::string& b) { return a.empty() ? b : a; };
        clips = {
            {"walk", either(first_existing({clip_prefix + "_loc_walk.ans"}), named({"loc_move_slow"}))},
            {"run", either(first_existing({clip_prefix + "_loc_run.ans"}), named({"loc_move_fast"}))},
            {"idle", either(first_existing({clip_prefix + "_idl_stand_breathe.ans"}), named({"idl_stand"}))},
            {"sit", first_existing({clip_prefix + "_idl_kneel_breathe.ans", clip_prefix + "_idl_lie_breathe.ans"})},
            {"attack", either(either(first_existing({clip_prefix + "_cbt_stand_combat_attack_light.ans",
                                                     clip_prefix + "_cbt_stand_combat_attack_heavy.ans",
                                                     clip_prefix + "_cbt_attack_add.ans"}),
                                     named({"cbt_", "attack"})),
                              named({"cbt_", "fire"}))},
            {"die", either(first_existing({clip_prefix + "_idl_incapacitated.ans",
                                           clip_prefix + "_incapacitated_idle.ans"}),
                           either(named({"incapacitated"}), first_existing({clip_prefix + "_idl_lie_breathe.ans"})))},
            // Flinching from a hit (the client plays it as damage lands).
            {"hit", either(first_existing({clip_prefix + "_rea_stand_combat_get_hit_light.ans",
                                           clip_prefix + "_rea_stand_get_hit_light.ans",
                                           clip_prefix + "_rea_std_get_hit_light.ans"}),
                           named({"get_hit"}))},
            // Special attacks (core/npc_special.h: a creature's poses 4 to
            // 6): Galaxies' special_1 and _2 and its ranged attack (a spit).
            {"special_1", first_existing({clip_prefix + "_cbt_stand_combat_attack_special_1.ans"})},
            {"special_2", first_existing({clip_prefix + "_cbt_stand_combat_attack_special_2.ans"})},
            {"ranged", first_existing({clip_prefix + "_cbt_attack_ranged.ans"})},
        };
    }
    for (const auto& [name, path] : clips) {
        if (!path.empty() && library.contains(path)) {
            request.clips.push_back(sample_animation(parse_keyframe_animation(library.read(path)), skeleton, name));
        }
    }
    if (kind == "all_b" && extra_clips) {
        auto extra = extra_clips(skeleton);
        request.clips.insert(request.clips.end(), std::make_move_iterator(extra.begin()),
                             std::make_move_iterator(extra.end()));
    }
    std::ostringstream quiet;
    const CharacterBounds extent = export_character(library, request, people_dir, quiet);
    if (bounds != nullptr) {
        *bounds = extent;
    }
    // A creature's body is its own (the hub file's [npc] Radius).
    const std::string radius = kind != "all_b" && shared.collision_radius > 0
                                   ? std::format(", radius {:.2f} m", shared.collision_radius)
                                   : "";
    log << std::format("  person {}: {} ({} worn{})\n", request.name, shared.appearance, request.meshes.size(), radius);
    return request.name;
}

// The hub's people ([npc] and [crowd] templates), as export_person, in
// <out_dir>/people/.
// A still look, drawn as the hub's people are (people/<name>.gltf): a
// creature lair's den. Galaxies' lair objects are props, not bodies: their
// most detailed mesh, unanimated.
void export_still_look(TreLibrary& library, ObjectTemplates& templates, const std::string& look,
                       const std::filesystem::path& people_dir, std::ostream& log) {
    const SharedObjectTemplate& shared = templates.shared(look);
    if (shared.appearance.empty()) {
        throw std::runtime_error("no appearance");
    }
    const StaticMesh mesh = load_static_appearance(library, shared.appearance);
    std::string name = std::filesystem::path(look).stem().string();
    if (name.starts_with("shared_")) {
        name = name.substr(7);
    }
    std::filesystem::create_directories(people_dir);
    Gltf gltf;
    std::ostringstream detail;
    GltfAssets assets(library, gltf, people_dir, detail);
    const int mesh_index = assets.add_static_mesh(mesh, name);
    gltf.nodes.push_back({.name = name, .mesh = mesh_index});
    gltf.scene_nodes = {0};
    gltf.write(people_dir / (name + ".gltf"));
    log << std::format("  lair {}: {}\n", name, shared.appearance);
}

std::vector<std::string> quest_looks(const CityExport& city, const char* key = "Template");

void export_people(TreLibrary& library, const CityExport& city, const std::filesystem::path& out_dir,
                   std::ostream& log, const HubClipProvider& bandit_clips = {}) {
    const core::Ini hub = core::Ini::load(city.hub);
    std::vector<std::pair<std::string, bool>> looks;
    const auto add_look = [&](const std::string& tpl, bool is_bandit) {
        // (A Battlefront II character, "characters/<name>": drawn from its own
        // export, not Galaxies'. Bug report 116's clone quartermaster.)
        if (tpl.starts_with("characters/")) return;
        for (auto& [existing, flag] : looks) {
            if (existing == tpl) {
                flag = flag || is_bandit;
                return;
            }
        }
        looks.emplace_back(tpl, is_bandit);
    };
    // Its own people, then its towns' (Town = lines: their files, as the
    // server reads them with the hub's).
    std::vector<core::Ini> files{hub};
    if (const core::Ini::Section* main_sec = hub.section("hub")) {
        for (const auto& [key, value] : main_sec->values) {
            if (key == "Town") {
                files.push_back(core::Ini::load(city.hub.parent_path() / value));
            }
        }
    }
    for (const core::Ini& file : files) {
        for (const core::Ini::Section& section : file.sections()) {
            if (section.name != "npc" && section.name != "crowd") {
                continue;
            }
            for (const auto& [key, value] : section.values) {
                if (key == "Template") {
                    add_look(value, false);
                }
            }
        }
    }
    // Its spawn files (Spawns = lines), and those of the instances on its
    // ground (galaxy.ini's [instance]s whose Bake is this bake: Exar Kun's
    // temple, IG-88's compound), whose people clients draw from this export
    // too, as they're on this planet's world; and those instances' own
    // people ([npc]s in their hub files).
    std::vector<std::filesystem::path> spawn_files;
    const auto add_spawns = [&](const core::Ini& ini, const std::filesystem::path& dir) {
        if (const core::Ini::Section* main_sec = ini.section("hub")) {
            for (const auto& [spawn_key, spawns] : main_sec->values) {  // Spawns = repeated
                if (spawn_key == "Spawns") spawn_files.push_back(dir / spawns);
            }
        }
    };
    add_spawns(hub, city.hub.parent_path());
    // game/hubs/: the hub's folder, or an instance hub's (instances/) above it
    // (a Battlefront map's people are its instances': Echo Base's).
    std::filesystem::path hubs_dir = city.hub.parent_path();
    if (!std::filesystem::exists(hubs_dir / "galaxy.ini") && std::filesystem::exists(hubs_dir.parent_path() / "galaxy.ini")) {
        hubs_dir = hubs_dir.parent_path();
    }
    const std::filesystem::path galaxy_file = hubs_dir / "galaxy.ini";
    if (std::filesystem::exists(galaxy_file) && !city.bake.empty()) {
        std::error_code ec;
        const auto ours = std::filesystem::weakly_canonical(city.bake, ec);
        const core::Ini galaxy = core::Ini::load(galaxy_file);
        for (const core::Ini::Section& section : galaxy.sections()) {
            if (section.name != "instance") continue;
            const auto bake = section.get("Bake");
            const auto instance_hub = section.get("Hub");
            if (!bake || !instance_hub) continue;
            if (std::filesystem::weakly_canonical(galaxy_file.parent_path() / *bake, ec) != ours) continue;
            const std::filesystem::path path = galaxy_file.parent_path() / *instance_hub;
            if (!std::filesystem::exists(path)) continue;
            const core::Ini instance = core::Ini::load(path);
            add_spawns(instance, path.parent_path());
            for (const core::Ini::Section& person : instance.sections()) {
                if (person.name != "npc") continue;
                if (const auto tpl = person.get("Template")) add_look(*tpl, false);
            }
        }
    }
    // Creature lairs' dens (a creature type's Lair, else the default the
    // server gives it): still looks.
    std::vector<std::string> still_looks{core::default_lair_template};
    for (const std::filesystem::path& spawns : spawn_files) {
        const core::Ini sp_ini = core::Ini::load(spawns);
        for (const core::Ini::Section& section : sp_ini.sections()) {
            // (An encounter's wards fight as outlaws do: their clips.)
            if (section.name == "creature_type" || section.name == "bandit_type" || section.name == "ward_type") {
                if (const auto tpl = section.get("Template")) {
                    add_look(*tpl, section.name != "creature_type");
                }
            }
            if (section.name == "creature_type") {
                if (const auto lair = section.get("Lair");
                    lair && std::find(still_looks.begin(), still_looks.end(), *lair) == still_looks.end()) {
                    still_looks.push_back(*lair);
                }
            }
        }
    }
    // Faction troopers (game/hubs/faction_troops.ini, every planet's): the
    // faction terminals' destroy missions send squads of them.
    const std::filesystem::path troops = hubs_dir / "faction_troops.ini";
    if (std::filesystem::exists(troops)) {
        const core::Ini troop_ini = core::Ini::load(troops);
        for (const core::Ini::Section& section : troop_ini.sections()) {
            if (section.name == "bandit_type") {
                if (const auto tpl = section.get("Template")) add_look(*tpl, true);
            }
        }
    }
    // Stage 12: companions (tamed creatures, assembled droids) are drawn as
    // the hub's people too: game/professions/specialists.ini, next to game/hubs/.
    const std::filesystem::path specialists = hubs_dir.parent_path() / "professions" / "specialists.ini";
    if (std::filesystem::exists(specialists)) {
        const core::Ini sp_ini = core::Ini::load(specialists);
        for (const core::Ini::Section& section : sp_ini.sections()) {
            if (section.name == "companion") {
                if (const auto tpl = section.get("Look")) {
                    add_look(*tpl, false);
                }
            }
        }
    }
    // Quest escorts' people on this planet (their steps' Follower:
    // docs/THEMEPARKS.md): drawn as the hub's people are.
    for (const std::string& look : quest_looks(city, "Follower")) add_look(look, false);
    ObjectTemplates templates(library);
    for (const auto& [look, is_bandit] : looks) {
        try {
            export_person(library, templates, look, out_dir / "people", log, nullptr,
                          is_bandit ? bandit_clips : HubClipProvider{});
        } catch (const std::exception& error) {
            log << std::format("  person {}: {}\n", look, error.what());
        }
    }
    for (const std::string& look : still_looks) {
        try {
            export_still_look(library, templates, look, out_dir / "people", log);
        } catch (const std::exception& error) {
            log << std::format("  lair {}: {}\n", look, error.what());
        }
    }
}

// A creature standing where the world snapshot places it: an upright prism
// (eight sides) of a radius and height, glTF space, facing outward.
void add_creature_body(float radius, float height, AppearanceCollision& out) {
    constexpr int sides = 8;
    const auto rim = [&](int i, float y) {
        const double a = 2 * std::numbers::pi * i / sides;
        return Vec3{float(radius * std::cos(a)), y, float(radius * std::sin(a))};
    };
    for (int i = 0; i < sides; ++i) {
        const Vec3 a = rim(i, 0), b = rim(i + 1, 0), c = rim(i + 1, height), d = rim(i, height);
        out.solids.push_back({a, c, b});
        out.solids.push_back({a, d, c});
        out.solids.push_back({Vec3{0, height, 0}, c, d});  // the top
        out.solids.push_back({Vec3{0, 0, 0}, a, b});        // the bottom
    }
}

// A room's shape (RoomShape), glTF space: its drawn mesh's triangles that
// aren't upright, and its highest point.
RoomShape room_shape(const StaticMesh& mesh) {
    RoomShape room;
    room.top = -1e30;
    for (const StaticMesh::Part& part : mesh.parts) {
        for (const Vec3& v : part.positions) {
            room.top = std::max(room.top, double(to_gltf(v).y));
        }
        for (size_t i = 0; i + 2 < part.indices.size(); i += 3) {
            const std::array<Vec3, 3> t{to_gltf(part.positions[part.indices[i]]),
                                        to_gltf(part.positions[part.indices[i + 1]]),
                                        to_gltf(part.positions[part.indices[i + 2]])};
            const Vec3 n = cross(t[1] - t[0], t[2] - t[0]);
            if (std::abs(n.y) > 0.1f * length(n)) {
                room.roof.push_back(t);
            }
        }
    }
    return room;
}

// A room's drawn floors, in glTF space: its render mesh's triangles facing
// up (by their vertices' normals). They reach its walls, where its walked
// floor (.flr) stops short of them.
void add_drawn_floors(const StaticMesh& mesh, std::vector<std::array<Vec3, 3>>& out) {
    for (const StaticMesh::Part& part : mesh.parts) {
        if (part.normals.size() != part.positions.size()) {
            continue;
        }
        for (size_t i = 0; i + 2 < part.indices.size(); i += 3) {
            const uint32_t a = part.indices[i], b = part.indices[i + 1], c = part.indices[i + 2];
            if (part.normals[a].y + part.normals[b].y + part.normals[c].y < 3 * 0.7f) {
                continue;
            }
            out.push_back({to_gltf(part.positions[a]), to_gltf(part.positions[b]), to_gltf(part.positions[c])});
        }
    }
}

// Whether the square [x, x + size] by [z, z + size] and a triangle, seen from
// above, overlap by more than a touch (separating axes: the square's and the
// triangle's edges' normals).
bool square_meets_triangle(double x, double z, double size, const std::array<Vec3, 3>& t) {
    const auto separated = [&](double ax, double az) {
        double s_lo = 1e300, s_hi = -1e300, t_lo = 1e300, t_hi = -1e300;
        for (const double cx : {x, x + size}) {
            for (const double cz : {z, z + size}) {
                s_lo = std::min(s_lo, cx * ax + cz * az), s_hi = std::max(s_hi, cx * ax + cz * az);
            }
        }
        for (const Vec3& v : t) {
            t_lo = std::min(t_lo, v.x * ax + v.z * az), t_hi = std::max(t_hi, v.x * ax + v.z * az);
        }
        const double touch = 1e-6 * (std::abs(ax) + std::abs(az));
        return s_hi <= t_lo + touch || t_hi <= s_lo + touch;
    };
    if (separated(1, 0) || separated(0, 1)) {
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        const Vec3& a = t[size_t(i)];
        const Vec3& b = t[size_t((i + 1) % 3)];
        if (separated(-(double(b.z) - a.z), double(b.x) - a.x)) {
            return false;
        }
    }
    return true;
}

// The height of a triangle's plane over (x, z) (its highest corner if it
// stands on edge).
double plane_height(const std::array<Vec3, 3>& t, double x, double z) {
    const double e1x = t[1].x - t[0].x, e1y = t[1].y - t[0].y, e1z = t[1].z - t[0].z;
    const double e2x = t[2].x - t[0].x, e2y = t[2].y - t[0].y, e2z = t[2].z - t[0].z;
    const double nx = e1y * e2z - e1z * e2y, ny = e1z * e2x - e1x * e2z, nz = e1x * e2y - e1y * e2x;
    if (std::abs(ny) < 1e-9) {
        return std::max({t[0].y, t[1].y, t[2].y});
    }
    return t[0].y - (nx * (x - t[0].x) + nz * (z - t[0].z)) / ny;
}

} // namespace

DrawnPoints::DrawnPoints(const StaticMesh& drawn) {
    std::unordered_set<int64_t> facing;  // normals_, to about a degree (0.02 a component)
    for (const StaticMesh::Part& part : drawn.parts) {
        for (size_t i = 0; i + 2 < part.indices.size(); i += 3) {
            const Vec3 a = to_gltf(part.positions[part.indices[i]]);
            const Vec3 b = to_gltf(part.positions[part.indices[i + 1]]);
            const Vec3 c = to_gltf(part.positions[part.indices[i + 2]]);
            const Vec3 normal = cross(b - a, c - a);
            if (length(normal) > 1e-8f) {
                triangles_.push_back({a, b, c});
                for (const Vec3 m : {normalized(normal), normalized(normal) * -1.0f}) {
                    const int64_t k = (std::lround(m.x / 0.02f) + 64) * 129 * 129 +
                                      (std::lround(m.y / 0.02f) + 64) * 129 + (std::lround(m.z / 0.02f) + 64);
                    if (facing.insert(k).second) normals_.push_back(m);
                }
            }
            const float longest = std::max({length(b - a), length(c - b), length(a - c)});
            const int n = std::clamp(int(std::ceil(longest / spacing)), 1, 400);
            for (int u = 0; u <= n; ++u) {
                for (int v = 0; v <= n - u; ++v) {
                    const float fu = float(u) / float(n), fv = float(v) / float(n);
                    const Vec3 p = a * (1 - fu - fv) + b * fu + c * fv;
                    grid_[key(p.x, p.z)].push_back(p);
                }
            }
        }
    }
}

bool DrawnPoints::enclosed(Vec3 p) const {
    static const std::vector<Vec3> rays = [] {
        // Skewed a little, so no ray runs along a face or an edge.
        const auto skew = [](Vec3 v) {
            return normalized(Vec3{0.9998f * v.x - 0.0152f * v.y + 0.0131f * v.z,
                                   0.0154f * v.x + 0.9998f * v.y - 0.0117f * v.z,
                                   -0.0129f * v.x + 0.0119f * v.y + 0.9998f * v.z});
        };
        std::vector<Vec3> out;
        for (const Vec3 axis : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}) {
            out.push_back(skew(axis));
            out.push_back(skew(axis * -1.0f));
        }
        for (const float x : {1.0f, -1.0f}) {
            for (const float y : {1.0f, -1.0f}) {
                for (const float z : {1.0f, -1.0f}) out.push_back(skew(Vec3{x, y, z}));
            }
        }
        return out;
    }();
    constexpr int may_miss = 3;
    int hits = 0, misses = 0;
    for (const Vec3& d : rays) {
        bool hit = false;
        for (const auto& t : triangles_) {  // (Moller and Trumbore's)
            const Vec3 e1 = t[1] - t[0], e2 = t[2] - t[0];
            const Vec3 pv = cross(d, e2);
            const float det = dot(e1, pv);
            if (std::abs(det) < 1e-10f) continue;
            const Vec3 tv = p - t[0];
            const float u = dot(tv, pv) / det;
            if (u < 0 || u > 1) continue;
            const Vec3 qv = cross(tv, e1);
            const float v = dot(d, qv) / det;
            if (v < 0 || u + v > 1) continue;
            if (dot(e2, qv) / det > 1e-4f) {
                hit = true;
                break;
            }
        }
        if (hit) {
            if (++hits >= int(rays.size()) - may_miss) return true;
        } else if (++misses > may_miss) {
            return false;
        }
    }
    return false;
}

// A model's floor-edge walls (add_floor_collision's: each uncrossable edge
// 3 m high, four triangles, both ways) cut down to what's drawn along them
// (bug reports 54 and 57). Galaxies' shuttleports kept people on their
// walkways and off the landing pad with edges no one sees: as 3 m walls
// they stood invisible over knee-high kerbs, stopping bodies and shots
// alike. Each now reaches only as high as the model is drawn along it (the
// middle of eight samples, within 0.35 m), and none where nothing is drawn
// above the floor. Returns how many edges were lowered or taken away.
size_t clip_walls_to_drawn(std::vector<std::array<Vec3, 3>>& walls, const DrawnPoints& drawn) {
    std::vector<std::array<Vec3, 3>> kept;
    kept.reserve(walls.size());
    size_t clipped = 0;
    size_t i = 0;
    const auto same = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
    for (; i + 3 < walls.size(); i += 4) {
        const Vec3 p = walls[i][0], q = walls[i][1];
        const float height = walls[i][2].y - q.y;
        const bool edge = same(walls[i + 1][0], p) && same(walls[i + 2][0], p) && same(walls[i + 3][0], p) &&
                          height > 0 && walls[i][2].x == q.x && walls[i][2].z == q.z;
        if (!edge) {  // (not one of add_floor_collision's: as it was)
            for (size_t k = 0; k < 4; ++k) kept.push_back(walls[i + k]);
            continue;
        }
        std::array<float, 8> drawn_to{};
        for (int k = 0; k < 8; ++k) {
            const Vec3 s = p + (q - p) * ((float(k) + 0.5f) / 8.0f);
            drawn_to[size_t(k)] = drawn.top(s.x, s.z, s.y - 0.5f, s.y + height + 0.5f) - s.y;
        }
        std::sort(drawn_to.begin(), drawn_to.end());
        const float to = std::clamp((drawn_to[3] + drawn_to[4]) * 0.5f, 0.0f, height);
        if (to >= height - 0.05f) {
            for (size_t k = 0; k < 4; ++k) kept.push_back(walls[i + k]);
            continue;
        }
        ++clipped;
        if (to < 0.15f) continue;  // nothing drawn over the floor there
        const Vec3 up{0, to, 0};
        kept.push_back({p, q, q + up});
        kept.push_back({p, q + up, p + up});
        kept.push_back({p, q + up, q});
        kept.push_back({p, p + up, q + up});
    }
    for (; i < walls.size(); ++i) kept.push_back(walls[i]);
    walls = std::move(kept);
    return clipped;
}

namespace {

// A convex polyhedron's face: its corners, counter-clockwise from outside.
using Face = std::vector<Vec3>;

// A closed convex polyhedron (its faces) cut by the plane dot(n, p) = s:
// what's under it, closed by a face of its own along the cut.
std::vector<Face> cut_polyhedron(const std::vector<Face>& faces, Vec3 n, float s) {
    constexpr float eps = 1e-5f;
    std::vector<Face> out;
    std::vector<Vec3> on;  // corners along the cut
    for (const Face& face : faces) {
        Face kept;
        for (size_t i = 0; i < face.size(); ++i) {
            const Vec3 a = face[i], b = face[(i + 1) % face.size()];
            const float da = dot(n, a) - s, db = dot(n, b) - s;
            if (da <= eps) {
                kept.push_back(a);
                if (da >= -eps) on.push_back(a);
            }
            if ((da < -eps && db > eps) || (da > eps && db < -eps)) {
                const Vec3 p = a + (b - a) * (da / (da - db));
                kept.push_back(p);
                on.push_back(p);
            }
        }
        if (kept.size() >= 3) out.push_back(std::move(kept));
    }
    if (on.size() >= 3) {
        // The cut's face: its corners round their middle, counter-clockwise
        // seen from n's side (u, w, n right-handed).
        Vec3 middle{};
        for (const Vec3& p : on) middle = middle + p;
        middle = middle * (1.0f / float(on.size()));
        const Vec3 u = normalized(cross(n, std::abs(n.x) < 0.9f ? Vec3{1, 0, 0} : Vec3{0, 1, 0}));
        const Vec3 w = cross(n, u);
        const auto angle = [&](const Vec3& p) { return std::atan2(dot(p - middle, w), dot(p - middle, u)); };
        std::sort(on.begin(), on.end(), [&](const Vec3& p, const Vec3& q) { return angle(p) < angle(q); });
        Face cap;
        for (const Vec3& p : on) {
            if (cap.empty() || length(p - cap.back()) > 1e-4f) cap.push_back(p);
        }
        if (cap.size() > 1 && length(cap.front() - cap.back()) <= 1e-4f) cap.pop_back();
        if (cap.size() >= 3) out.push_back(std::move(cap));
    }
    return out;
}

// 64 directions spread evenly over the sphere (a Fibonacci spiral).
const std::vector<Vec3>& spread_directions() {
    static const std::vector<Vec3> directions = [] {
        std::vector<Vec3> out;
        constexpr int count = 64;
        const double turn = std::numbers::pi * (3 - std::sqrt(5.0));
        for (int i = 0; i < count; ++i) {
            const double y = 1 - 2 * (i + 0.5) / count, r = std::sqrt(1 - y * y);
            out.push_back({float(std::cos(turn * i) * r), float(y), float(std::sin(turn * i) * r)});
        }
        return out;
    }();
    return directions;
}

// Bug report 143: a solid piece cut back to what's drawn inside it, any
// way, if it's closed and convex (Galaxies' boxes and cylinders, a convex
// hull) and reaches more than 0.3 m past it. The Lucky Despot's engines
// lying in Mos Eisley have a cylinder each, round the drawn engine but full
// width to its end, where the engine tapers to a point: placed tilted, its
// rim stood as a ledge in the air beside it, which people stood on. The
// piece is cut by the planes through the farthest drawn point inside it
// facing its own faces' ways, its drawn triangles' (both ways) and 64 ways
// besides, where it reaches past them: about the hull of what's drawn
// inside it, and of what of it is inside what's drawn (DrawnPoints::
// enclosed), and never inside that hull. Nothing (left as it is) if it's
// open, not convex, has under four drawn points inside, or needs no cut.
std::optional<std::vector<std::array<Vec3, 3>>> trim_convex_to_drawn(std::vector<std::array<Vec3, 3>> piece,
                                                                     const DrawnPoints& drawn) {
    if (piece.size() < 4) return std::nullopt;
    // Facing in (as some test boxes are): turned out, and back at the end.
    double volume = 0;
    for (const auto& t : piece) volume += dot(t[0], cross(t[1], t[2])) / 6.0;
    const bool inward = volume < 0;
    if (inward) {
        for (auto& t : piece) std::swap(t[1], t[2]);
    }
    // Closed: each edge met once each way (corners to the millimetre).
    const auto corner = [](const Vec3& v) {
        return std::format("{} {} {}", std::lround(v.x * 1000), std::lround(v.y * 1000), std::lround(v.z * 1000));
    };
    std::map<std::pair<std::string, std::string>, int> edges;
    for (const auto& t : piece) {
        for (size_t i = 0; i < 3; ++i) ++edges[{corner(t[i]), corner(t[(i + 1) % 3])}];
    }
    for (const auto& [edge, count] : edges) {
        const auto back = edges.find({edge.second, edge.first});
        if (back == edges.end() || back->second != count) return std::nullopt;
    }
    // Convex: every corner behind every face (to a centimetre).
    struct Plane {
        Vec3 n;
        float h;
    };
    std::vector<Plane> planes;
    Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    for (const auto& t : piece) {
        const Vec3 n = cross(t[1] - t[0], t[2] - t[0]);
        if (length(n) > 1e-6f) planes.push_back({normalized(n), dot(normalized(n), t[0])});
        for (const Vec3& v : t) {
            lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
            hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
        }
    }
    if (planes.size() < 4) return std::nullopt;
    for (const Plane& plane : planes) {
        for (const auto& t : piece) {
            for (const Vec3& v : t) {
                if (dot(plane.n, v) - plane.h > 0.01f) return std::nullopt;
            }
        }
    }
    // What's drawn inside it (to 5 cm).
    constexpr float within = 0.05f;
    std::vector<Vec3> inside;
    drawn.each_in(lo.x - within, hi.x + within, lo.z - within, hi.z + within, [&](const Vec3& d) {
        if (d.y < lo.y - within || d.y > hi.y + within) return;
        for (const Plane& plane : planes) {
            if (dot(plane.n, d) - plane.h > within) return;
        }
        inside.push_back(d);
    });
    if (inside.size() < 4) return std::nullopt;

    std::vector<Vec3> directions;
    for (const Plane& plane : planes) directions.push_back(plane.n);
    const std::vector<Vec3>& facing = drawn.normals();
    const size_t step = std::max<size_t>(1, (facing.size() + 1023) / 1024);  // at most 1024 of them
    for (size_t i = 0; i < facing.size(); i += step) directions.push_back(facing[i]);
    for (const Vec3& d : spread_directions()) directions.push_back(d);

    std::vector<Face> whole;
    for (const auto& t : piece) whole.push_back({t[0], t[1], t[2]});
    // The piece cut back to about the hull of `keep`; nothing if no cut.
    const auto cut_to = [&](const std::vector<Vec3>& keep) -> std::optional<std::vector<Face>> {
        std::vector<Face> faces = whole;
        bool cut = false;
        for (const Vec3& d : directions) {
            float reach = -1e30f, drawn_to = -1e30f;
            for (const Face& face : faces) {
                for (const Vec3& v : face) reach = std::max(reach, dot(d, v));
            }
            for (const Vec3& p : keep) drawn_to = std::max(drawn_to, dot(d, p));
            if (reach - drawn_to <= 0.3f) continue;
            faces = cut_polyhedron(faces, d, drawn_to);
            cut = true;
            if (faces.size() < 4) return std::nullopt;  // (can't be: what's kept stays)
        }
        if (!cut) return std::nullopt;
        return faces;
    };
    std::optional<std::vector<Face>> faces = cut_to(inside);
    if (!faces) return std::nullopt;
    // What that takes away, sampled: any of it inside what's drawn is kept
    // too. Galaxies draws a pillar as an open shell (no faces where its
    // plinth meets the ground or its shaft meets the plinth), and a box set
    // just inside it has only that shell's crossing edges drawn inside it:
    // cut to those alone, Coronet's arches' pillars were left a sliver at
    // their tops and their columns' plinths none.
    {
        std::vector<Plane> left;  // the cut piece's faces
        for (const Face& face : *faces) {
            Vec3 n{};  // (its triangles' together: a face may start along a straight edge)
            for (size_t i = 1; i + 1 < face.size(); ++i) n = n + cross(face[i] - face[0], face[i + 1] - face[0]);
            if (length(n) > 1e-6f) left.push_back({normalized(n), dot(normalized(n), face[0])});
        }
        const Vec3 size = hi - lo;
        const float spacing = std::max(0.15f, std::cbrt(std::max(size.x * size.y * size.z, 1e-3f) / 20000.0f));
        std::vector<Vec3> held;
        for (float x = lo.x + spacing * 0.5f; x < hi.x; x += spacing) {
            for (float y = lo.y + spacing * 0.5f; y < hi.y; y += spacing) {
                for (float z = lo.z + spacing * 0.5f; z < hi.z; z += spacing) {
                    const Vec3 p{x, y, z};
                    const auto beyond = [&](const std::vector<Plane>& of, float by) {
                        for (const Plane& plane : of) {
                            if (dot(plane.n, p) - plane.h > by) return true;
                        }
                        return false;
                    };
                    if (beyond(planes, -0.01f) || !beyond(left, 0.01f)) continue;  // not in it, or kept
                    if (drawn.enclosed(p)) held.push_back(p);
                }
            }
        }
        if (!held.empty()) {
            inside.insert(inside.end(), held.begin(), held.end());
            faces = cut_to(inside);
            if (!faces) return std::nullopt;
        }
    }
    std::vector<std::array<Vec3, 3>> out;
    for (const Face& face : *faces) {
        for (size_t i = 1; i + 1 < face.size(); ++i) {
            std::array<Vec3, 3> t{face[0], face[i], face[i + 1]};
            if (length(cross(t[1] - t[0], t[2] - t[0])) <= 2e-6f) continue;  // a sliver along a straight edge
            if (inward) std::swap(t[1], t[2]);
            out.push_back(t);
        }
    }
    return out;
}

} // namespace

// A model's solid pieces (its extents: boxes, cylinders, hulls) cut down to
// what's drawn over them (bug reports 54 and 57). Some of Galaxies' extents
// stand well over what they bound (a box round a low wall, a plinth's round
// a statue): invisible walls. A piece (its triangles joined by shared
// corners) that stands more than 0.3 m over the highest drawn point over
// its own footprint has its corners above that brought down to it, and one
// with nothing drawn over its bottom is taken away; one with no footprint
// (a lone upright face) is left as it is. Never lower than anything drawn
// over it. Then each closed convex piece is cut back to what's drawn inside
// it any way, not only from above (trim_convex_to_drawn, bug report 143).
// Returns how many pieces were cut.
size_t clip_solids_to_drawn(std::vector<std::array<Vec3, 3>>& solids, const DrawnPoints& drawn) {
    const size_t n = solids.size();
    if (n == 0) return 0;
    // Pieces: triangles sharing a corner (to the millimetre).
    std::vector<size_t> parent(n);
    for (size_t i = 0; i < n; ++i) parent[i] = i;
    const auto root = [&](size_t i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    };
    std::unordered_map<std::string, size_t> corner_of;
    for (size_t i = 0; i < n; ++i) {
        for (const Vec3& v : solids[i]) {
            const std::string k = std::format("{} {} {}", std::lround(v.x * 1000), std::lround(v.y * 1000),
                                              std::lround(v.z * 1000));
            const auto [it, added] = corner_of.emplace(k, i);
            if (!added) parent[root(i)] = root(it->second);
        }
    }
    std::unordered_map<size_t, std::vector<size_t>> pieces;
    for (size_t i = 0; i < n; ++i) pieces[root(i)].push_back(i);
    std::vector<bool> dropped(n, false);
    size_t cut = 0;
    std::unordered_set<size_t> lowered;  // pieces cut so far, by their first triangle
    for (const auto& [_, tris] : pieces) {
        float lo_x = 1e30f, hi_x = -1e30f, lo_y = 1e30f, hi_y = -1e30f, lo_z = 1e30f, hi_z = -1e30f;
        for (const size_t t : tris) {
            for (const Vec3& v : solids[t]) {
                lo_x = std::min(lo_x, v.x), hi_x = std::max(hi_x, v.x);
                lo_y = std::min(lo_y, v.y), hi_y = std::max(hi_y, v.y);
                lo_z = std::min(lo_z, v.z), hi_z = std::max(hi_z, v.z);
            }
        }
        if (hi_y - lo_y < 0.5f) continue;
        // Whether (x, z) is under it: inside one of its faces seen from above
        // (a box turned in its model covers less than its bounds).
        const auto under = [&](float x, float z) {
            for (const size_t t : tris) {
                const Vec3 &a = solids[t][0], &b = solids[t][1], &c = solids[t][2];
                const float d = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
                if (std::abs(d) < 1e-6f) continue;
                const float u = ((x - a.x) * (c.z - a.z) - (c.x - a.x) * (z - a.z)) / d;
                const float v = ((b.x - a.x) * (z - a.z) - (x - a.x) * (b.z - a.z)) / d;
                if (u >= -1e-4f && v >= -1e-4f && u + v <= 1 + 1e-4f) return true;
            }
            return false;
        };
        // The highest drawn point over its footprint (within a quarter metre).
        float top = lo_y - 1;
        bool footprint = false;
        const int steps_x = std::clamp(int(std::ceil((hi_x - lo_x) / 0.25f)), 1, 400);
        const int steps_z = std::clamp(int(std::ceil((hi_z - lo_z) / 0.25f)), 1, 400);
        for (int ix = 0; ix <= steps_x; ++ix) {
            for (int iz = 0; iz <= steps_z; ++iz) {
                const float x = lo_x + (hi_x - lo_x) * float(ix) / float(steps_x);
                const float z = lo_z + (hi_z - lo_z) * float(iz) / float(steps_z);
                if (!under(x, z)) continue;
                footprint = true;
                top = std::max(top, drawn.top(x, z, lo_y - 1, hi_y + 0.5f, 0.25f));
            }
        }
        if (!footprint || top >= hi_y - 0.3f) continue;
        ++cut;
        lowered.insert(tris.front());
        if (top < lo_y + 0.15f) {  // nothing drawn over it
            for (const size_t t : tris) dropped[t] = true;
            continue;
        }
        for (const size_t t : tris) {
            for (Vec3& v : solids[t]) v.y = std::min(v.y, top);
        }
    }
    // Then each piece left cut back to what's drawn inside it, any way
    // (bug report 143), in place of its triangles.
    std::unordered_map<size_t, std::vector<std::array<Vec3, 3>>> trimmed;  // by its first triangle
    for (const auto& [_, tris] : pieces) {
        if (dropped[tris.front()]) continue;
        std::vector<std::array<Vec3, 3>> piece;
        for (const size_t t : tris) piece.push_back(solids[t]);
        if (auto cut_back = trim_convex_to_drawn(std::move(piece), drawn)) {
            trimmed.emplace(tris.front(), std::move(*cut_back));
            if (!lowered.contains(tris.front())) ++cut;
        }
    }
    std::vector<std::array<Vec3, 3>> kept;
    kept.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        if (dropped[i]) continue;
        const size_t first = pieces.at(root(i)).front();
        const auto found = trimmed.find(first);
        if (found == trimmed.end()) {
            kept.push_back(solids[i]);
        } else if (i == first) {
            kept.insert(kept.end(), found->second.begin(), found->second.end());
        }
    }
    solids = std::move(kept);
    return cut;
}

namespace {

// How much of a collision mesh (m2) is nowhere near what's drawn: more than
// half a metre from any drawn surface, sampled about every half metre.
double undrawn_area(const std::vector<std::array<Vec3, 3>>& triangles, const DrawnPoints& drawn) {
    double area = 0;
    for (const auto& t : triangles) {
        const double a = 0.5 * length(cross(t[1] - t[0], t[2] - t[0]));
        if (a < 1e-4) continue;
        const float longest = std::max({length(t[1] - t[0]), length(t[2] - t[1]), length(t[0] - t[2])});
        const int n = std::clamp(int(std::ceil(longest / 0.5f)), 1, 60);
        int far = 0, all = 0;
        for (int u = 0; u <= n; ++u) {
            for (int v = 0; v <= n - u; ++v) {
                const float fu = float(u) / float(n), fv = float(v) / float(n);
                ++all;
                if (!drawn.near(t[0] * (1 - fu - fv) + t[1] * fu + t[2] * fv, 0.5f)) ++far;
            }
        }
        area += a * double(far) / double(all);
    }
    return area;
}

// A template as the client keys it: lower case, without "shared_".
std::string look_key(std::string_view template_name) {
    std::string path = normalize_path(std::string(template_name));
    std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    const size_t slash = path.rfind('/');
    const size_t name = slash == std::string::npos ? 0 : slash + 1;
    if (path.compare(name, 7, "shared_") == 0) path.erase(name, 7);
    return path;
}

// The looks of the quest objects a hub's quest files name (their [step]s'
// Template, each of a ;-separated list; or another key's: an escort's
// Follower): files or folders of .ini files,
// as its [hub]'s Quests = lines name them. Only steps on this planet (the
// bake's: a step's Planet, else its quest's; none: any), as the server
// counts them: the Legacy's quest folder is every planet's.
std::vector<std::string> quest_looks(const CityExport& city, const char* key) {
    std::vector<std::string> out;
    if (city.hub.empty()) return out;
    const core::Ini hub = core::Ini::load(city.hub);
    // A dungeon's panels in the hub file itself (docs/DUNGEONS.md, E4 and
    // D2): a [gate]'s, [forge]'s, [switch]'s, [exit]'s (E1) or [console]'s (D3) PanelLook, a
    // [container]'s Look (or the gate's default terminal), placed by the
    // client as a quest object's look is.
    if (std::string_view(key) == "Template") {
        // (Its towns' files too: the Corellian Corvette's documents, D3.)
        std::vector<core::Ini> files{hub};
        if (const core::Ini::Section* main_sec = hub.section("hub")) {
            for (const auto& [town_key, value] : main_sec->values) {
                if (town_key == "Town") files.push_back(core::Ini::load(city.hub.parent_path() / value));
            }
        }
        for (const core::Ini& file : files) {
            for (const core::Ini::Section& section : file.sections()) {
                const bool panel = section.name == "gate" || section.name == "forge" || section.name == "switch" ||
                                   section.name == "exit" || section.name == "console";
                if (!panel && section.name != "container") continue;
                if (section.name == "gate" && !section.get("Panel")) continue;
                std::string look = section.get("PanelLook").value_or(section.get("Look").value_or(
                    section.name == "container" ? "" : "object/static/structure/general/shared_data_terminal_wall_s1.iff"));
                if (!look.empty() && std::find(out.begin(), out.end(), look) == out.end()) out.push_back(look);
            }
        }
    }
    const core::Ini::Section* main_sec = hub.section("hub");
    if (main_sec == nullptr) return out;
    std::vector<std::filesystem::path> files;
    for (const auto& [key, value] : main_sec->values) {
        if (key != "Quests") continue;
        const std::filesystem::path path = city.hub.parent_path() / value;
        if (std::filesystem::is_directory(path)) {
            for (const auto& entry : std::filesystem::directory_iterator(path)) {
                if (entry.is_regular_file() && entry.path().extension() == ".ini") files.push_back(entry.path());
            }
        } else if (std::filesystem::exists(path)) {
            files.push_back(path);
        }
    }
    std::sort(files.begin(), files.end());
    const std::string planet = core::normalize_planet(city.bake.filename().string());
    for (const std::filesystem::path& file : files) {
        const core::Ini quests = core::Ini::load(file);  // (kept: its sections are looped over)
        std::string quest_planet;
        for (const core::Ini::Section& section : quests.sections()) {
            if (section.name == "quest") {
                quest_planet = core::normalize_planet(section.get("Planet").value_or(""));
                continue;
            }
            if (section.name != "step") continue;
            const std::string step_planet =
                section.get("Planet") ? core::normalize_planet(*section.get("Planet")) : quest_planet;
            if (!step_planet.empty() && step_planet != planet) continue;
            const std::string list = section.get(key).value_or("");
            std::string_view rest = list;
            while (!rest.empty()) {
                const size_t semicolon = rest.find(';');
                std::string one(rest.substr(0, semicolon));
                one.erase(0, one.find_first_not_of(" \t"));
                one.erase(one.find_last_not_of(" \t") + 1);
                if (!one.empty() && std::find(out.begin(), out.end(), one) == out.end()) out.push_back(one);
                rest = semicolon == std::string_view::npos ? std::string_view() : rest.substr(semicolon + 1);
            }
        }
    }
    return out;
}

} // namespace

void export_city(TreLibrary& library, const CityExport& city, std::ostream& log) {
    std::vector<SnapshotNode> nodes =
        city.use_nodes ? city.nodes : parse_world_snapshot(library.read(normalize_path(city.snapshot)));
    // Each hub file (a town's) on its own, as if it were the only one.
    std::vector<CityExport> per_hub;
    for (const std::filesystem::path& hub : city.more_hubs) {
        per_hub.push_back(city);
        per_hub.back().hub = hub;
    }
    if (!city.hub.empty()) {
        per_hub.insert(per_hub.begin(), city);
    }
    for (const CityExport& one : per_hub) {
        const std::vector<SnapshotNode> terminals = recruiters(one);
        nodes.insert(nodes.end(), terminals.begin(), terminals.end());
        log << std::format("{} placed terminal(s) from {}\n", terminals.size(), one.hub.string());
    }
    // A hub file's [ground]s: snapshot objects that float over our bake's
    // terrain (Anchorhead's wind generators, 80 m up at the foot of its
    // plateau), put on it, or at its Height. Each names its object's
    // Template and Position (x z, within 3 m).
    for (const CityExport& one : per_hub) {
        const core::Ini hub = core::Ini::load(one.hub);
        std::optional<core::Heightfield> terrain;
        for (const core::Ini::Section& section : hub.sections()) {
            if (section.name != "ground") continue;
            const std::string wanted = normalize_path(section.get("Template").value_or(""));
            std::istringstream fields(section.get("Position").value_or(""));
            double x = 0, z = 0;
            if (wanted.empty() || !(fields >> x >> z)) {
                throw std::runtime_error(one.hub.string() + ": a [ground] needs Template and Position = x z");
            }
            if (!terrain) terrain = core::load_bake(city.bake);
            size_t moved = 0;
            for (SnapshotNode& node : nodes) {
                if (node.parent_id != 0 || normalize_path(node.template_name) != wanted ||
                    std::hypot(node.position.x - x, node.position.z - z) > 3.0) {
                    continue;
                }
                node.position.y = float(section.number("Height", terrain->height_at(-node.position.x, node.position.z)));
                ++moved;
            }
            log << std::format("[ground] {} at {} {}: {} put on the ground\n", wanted, x, z, moved);
        }
    }
    // A hub file's [remove]s: snapshot objects left out, drawn and collided
    // nowhere (Bestine's sandstone wall standing inside its hospital's
    // corner). Each names its object's Template and Position (x z, within 3 m).
    constexpr int removed_parent = -9;  // (placed only from parents 0, -1, -2 and -3)
    for (const CityExport& one : per_hub) {
        const core::Ini hub = core::Ini::load(one.hub);
        for (const core::Ini::Section& section : hub.sections()) {
            if (section.name != "remove") continue;
            const std::string wanted = normalize_path(section.get("Template").value_or(""));
            std::istringstream fields(section.get("Position").value_or(""));
            double x = 0, z = 0;
            if (wanted.empty() || !(fields >> x >> z)) {
                throw std::runtime_error(one.hub.string() + ": a [remove] needs Template and Position = x z");
            }
            size_t removed = 0;
            for (SnapshotNode& node : nodes) {
                if (node.parent_id != 0 || normalize_path(node.template_name) != wanted ||
                    std::hypot(node.position.x - x, node.position.z - z) > 3.0) {
                    continue;
                }
                node.parent_id = removed_parent;
                ++removed;
            }
            log << std::format("[remove] {} at {} {}: {} left out\n", wanted, x, z, removed);
        }
    }
    std::vector<CityArea> areas = city.areas;
    if (areas.empty()) {
        areas.push_back({city.bake.filename().string(), city.center_x, city.center_z, city.radius});
    }
    // The town an object stands in (its index in areas), or -1. A site first:
    // one at a town's edge (Mos Eisley's reaches 700 m out) is still a site.
    const auto area_of = [&](const SnapshotNode& node) {
        for (const bool sites : {true, false}) {
            for (size_t i = 0; i < areas.size(); ++i) {
                if (areas[i].site == sites &&
                    std::hypot(node.position.x - areas[i].center_x, node.position.z - areas[i].center_z) <=
                        areas[i].radius) {
                    return int(i);
                }
            }
        }
        return -1;
    };
    size_t area = 0;  // the town being placed
    const std::filesystem::path out_dir = !city.models_dir.empty()
                                              ? city.models_dir
                                              : city.bake.parent_path() / (city.bake.filename().string() + "_city");
    const std::string out_name = out_dir.filename().string();
    std::filesystem::create_directories(out_dir);

    ObjectTemplates templates(library);
    AppearanceCollisions collisions(library);
    std::map<std::string, Model> models;  // appearance or portal layout path -> model
    std::map<std::string, int> skipped;   // why objects weren't placed
    // What's inside what: a building holds its cells, a cell its furniture.
    std::map<int32_t, std::vector<const SnapshotNode*>> children;
    for (const SnapshotNode& node : nodes) {
        if (node.parent_id > 0) {
            children[node.parent_id].push_back(&node);
        }
    }

    std::ostringstream objects;
    objects << "{\n  \"city\": " << std::format("\"{}\"", out_name) << ",\n  \"objects\": [";
    core::MapCollision collision;
    std::vector<core::Lift> lifts;  // game space
    // Per town: every building's rooms' walked floors, game space, and their drawn floors.
    std::vector<std::vector<std::array<Vec3, 3>>> rooms(areas.size());
    std::vector<std::vector<std::array<Vec3, 3>>> drawn_rooms(areas.size());
    // Their rooms' shapes, game space, and which one each triangle's in (Model::room_shapes).
    std::vector<std::vector<RoomShape>> room_shapes(areas.size());
    std::vector<std::vector<int>> room_of(areas.size()), drawn_room_of(areas.size());
    // And their outsides' (walked, drawn).
    std::vector<std::vector<std::array<Vec3, 3>>> outsides(areas.size());
    std::vector<std::vector<std::array<Vec3, 3>>> drawn_outsides(areas.size());
    size_t placed_count = 0, furniture = 0, doors = 0;
    size_t stood_in = 0;  // props placed outdoors colliding as drawn (Model::stand_in)
    // Galaxies' door styles: each one's door, how far it slides and how fast.
    struct DoorStyle {
        std::string appearance;
        Vec3 move;
        float open_time = 0.5f, close_time = 0.5f, radius = 3;
    };
    std::map<std::string, DoorStyle> door_styles;
    if (library.contains("datatables/appearance/door_style.iff")) {
        const DataTable table = parse_datatable(library.read("datatables/appearance/door_style.iff"));
        for (size_t row = 0; row < table.rows.size(); ++row) {
            DoorStyle style;
            style.appearance = normalize_path(table.text(row, table.column("doorAppearance")));
            style.move = {table.number(row, table.column("doorMoveX")), table.number(row, table.column("doorMoveY")),
                          table.number(row, table.column("doorMoveZ"))};
            style.open_time = table.number(row, table.column("openTime"));
            style.close_time = table.number(row, table.column("closeTime"));
            style.radius = table.number(row, table.column("triggerRadius"));
            door_styles[table.text(row, table.column("doorStyleName"))] = style;
        }
    }
    // Places one object; `inside` is the index of the building it's in
    // (-1 if none) and `cell` its cell there. Returns whether it was placed.
    // A model, exported the first time it's asked for; null if it couldn't be.
    const auto model_for = [&](const std::string& source, bool building) -> const Model* {
        auto found = models.find(source);
        if (found == models.end()) {
            Model model;
            try {
                if (building) {
                    // Every cell, with its lights (and its .collision for
                    // `--building`); the city's collision is gathered here.
                    std::ostringstream quiet;
                    export_building(library, source, stem_of(source), out_dir, quiet);
                    const PortalLayout layout = parse_portal_layout(library.read(source));
                    // SWBFO's changes to it (the starport's back gates), as export_building drew them.
                    const std::optional<BuildingPatch> patch = patch_building(library, source, layout, log);
                    std::set<int32_t> doorways;
                    for (size_t c = 0; c < layout.cells.size(); ++c) {
                        const PortalLayout::Cell& cell_layout = layout.cells[c];
                        if (c == 0) {
                            model.collision = collisions.load(cell_layout.appearance);  // the outside
                            model.collision.floors.clear();  // its own floors come with the cells below
                            model.collision.walls.clear();
                        }
                        std::optional<FloorMesh> patched_floor;
                        if (c == 0 && patch && patch->has_outside) {
                            patched_floor = patch->outside_floor;
                        } else if (patch && patch->floors.contains(c)) {
                            patched_floor = patch->floors.at(c);
                        } else if (!cell_layout.floor.empty()) {
                            patched_floor = parse_floor(library.read(cell_layout.floor));
                        }
                        if (patched_floor) {
                            const FloorMesh& floor = *patched_floor;
                            add_floor_collision(floor, Mat4{}, model.collision);
                            if (c == 0) {
                                AppearanceCollision outside;
                                add_floor_collision(floor, Mat4{}, outside);
                                model.outside = std::move(outside.floors);
                                model.outside_floors = model.collision.floors.size();
                            }
                            if (c > 0) {
                                AppearanceCollision room;
                                add_floor_collision(floor, Mat4{}, room);
                                model.rooms.insert(model.rooms.end(), room.floors.begin(), room.floors.end());
                                if (cell_layout.name.starts_with("elevator")) {
                                    model.lifts.push_back(room.floors);
                                }
                            }
                        }
                        const StaticMesh drawn = c == 0 && patch && patch->has_outside
                                                     ? patch->outside
                                                     : load_static_appearance(library, cell_layout.appearance);
                        add_drawn_floors(drawn, c > 0 ? model.drawn_rooms : model.drawn_outside);
                        if (c == 0) {
                            model.shell = building_shell(drawn);
                        }
                        if (c > 0) {
                            model.room_shapes.push_back(room_shape(drawn));
                            model.room_of.resize(model.rooms.size(), int(model.room_shapes.size()) - 1);
                            model.drawn_room_of.resize(model.drawn_rooms.size(), int(model.room_shapes.size()) - 1);
                        }
                        // A doorway's door, named on either side: once.
                        for (const PortalLayout::CellPortal& link : cell_layout.portals) {
                            if (!link.door_style.empty() && link.has_door_hardpoint &&
                                doorways.insert(link.portal).second) {
                                model.doors.push_back({link.door_style, int(c), link.door_transform});
                            } else if (!link.door_style.empty() && !link.has_door_hardpoint) {
                                ++skipped["door without a hardpoint"];
                            }
                        }
                    }
                    if (patch) {
                        // Its added cells are rooms like Galaxies' own.
                        for (const BuildingPatch::Cell& cell : patch->cells) {
                            add_floor_collision(cell.floor, Mat4{}, model.collision);
                            AppearanceCollision room;
                            add_floor_collision(cell.floor, Mat4{}, room);
                            model.rooms.insert(model.rooms.end(), room.floors.begin(), room.floors.end());
                            add_drawn_floors(cell.mesh, model.drawn_rooms);
                            model.room_shapes.push_back(room_shape(cell.mesh));
                            model.room_of.resize(model.rooms.size(), int(model.room_shapes.size()) - 1);
                            model.drawn_room_of.resize(model.drawn_rooms.size(), int(model.room_shapes.size()) - 1);
                        }
                        for (size_t i = 0; i < patch->doors.size(); ++i) {
                            const BuildingPatch::Door& door = patch->doors[i];
                            model.patched_doors.push_back({out_name + "/" + patched_door_name(stem_of(source), i) + ".gltf",
                                                           door.origin, door.slide, door.open_time, door.close_time,
                                                           door.radius});
                        }
                    }
                    model.building = true;
                } else {
                    Gltf gltf;
                    GltfAssets assets(library, gltf, out_dir, log);
                    const std::string name = stem_of(source);
                    gltf.nodes.push_back({.name = name, .mesh = assets.add_static_mesh(load_static_appearance(library, source), name)});
                    gltf.scene_nodes = {0};
                    gltf.write(out_dir / (name + ".gltf"));
                    model.collision = collisions.load(source);
                    if (!model.collision.walls.empty() || !model.collision.solids.empty()) {
                        const DrawnPoints drawn(load_static_appearance(library, source));
                        if (const size_t lowered = clip_walls_to_drawn(model.collision.walls, drawn)) {
                            log << std::format("  {}: {} floor-edge walls cut to what's drawn\n", source, lowered);
                        }
                        if (const size_t cut = clip_solids_to_drawn(model.collision.solids, drawn)) {
                            log << std::format("  {}: {} solid pieces cut to what's drawn\n", source, cut);
                        }
                        const double undrawn = undrawn_area(model.collision.solids, drawn);
                        if (undrawn > 0.5) {
                            log << std::format("  UNDRAWN {}: {:.1f} m2 of its solids drawn nowhere\n", source, undrawn);
                        }
                    }
                    // A model stands outside: its floors are outside floors
                    // (a filler building's yard reached 20 m into a house).
                    model.outside_floors = model.collision.floors.size();
                    if (model.collision.solids.empty()) {
                        // Nothing to stop anyone (its extent none, or only a
                        // sphere bounding it): what it looks like, then, up
                        // to over a body's head (so a tent's canopy or a
                        // beam overhead isn't a roof a hub puts people on).
                        // Drawn as Galaxies' collision meshes turn
                        // (counter-clockwise from outside), so into glTF
                        // space as they go.
                        constexpr float overhead = 2.0f;  // m over its foot
                        // A level patch at its foot (a debris pile's dirt,
                        // drawn on the ground) is ground, which the terrain
                        // is already: as a floor it reached through a
                        // house's wall in Anchorhead, over the stairs to its
                        // cellar.
                        constexpr float foot = 0.15f;  // m
                        for (const StaticMesh::Part& part : load_lowest_detail_appearance(library, source).parts) {
                            for (size_t i = 0; i + 2 < part.indices.size(); i += 3) {
                                const Vec3 a = to_gltf(part.positions[part.indices[i]]);
                                const Vec3 b = to_gltf(part.positions[part.indices[i + 1]]);
                                const Vec3 c = to_gltf(part.positions[part.indices[i + 2]]);
                                const Vec3 n = cross(b - a, c - a);
                                const bool patch = std::max({std::abs(a.y), std::abs(b.y), std::abs(c.y)}) < foot &&
                                                   std::abs(n.y) > 0.95f * length(n);
                                if (std::min({a.y, b.y, c.y}) < overhead && length(n) > 1e-8 && !patch) {
                                    model.stand_in.push_back({a, c, b});
                                }
                            }
                        }
                    }
                }
                model.file = out_name + "/" + stem_of(source) + ".gltf";
                // Signed volume of the solids: positive when they face
                // outward, as a closed skin should.
                double volume = 0;
                for (const auto& t : model.collision.solids) {
                    volume += dot(t[0], cross(t[1], t[2])) / 6.0;
                }
                log << std::format("  {} {}: {} solid ({:.1f} m3), {} floor, {} wall triangles{}{}\n",
                                   building ? "building" : "model", source, model.collision.solids.size(), volume,
                                   model.collision.floors.size(), model.collision.walls.size(),
                                   building ? std::format(", {} doors, shell {} roof and {} wall triangles",
                                                          model.doors.size(), model.shell.roofs.size(),
                                                          model.shell.walls.size())
                                            : "",
                                   model.stand_in.empty()
                                       ? ""
                                       : std::format(", {} drawn triangles standing in", model.stand_in.size()));
            } catch (const std::exception& error) {
                log << std::format("  {}: {}\n", source, error.what());
            }
            found = models.emplace(source, std::move(model)).first;
        }
        return found->second.file.empty() ? nullptr : &found->second;
    };

    // A creature the snapshot places (a ronto, a saddled dewback): exported
    // as a person is, once per template, with a body of its own: its
    // template's collision radius and height, or (a static creature's
    // template has none) its meshes' in their bind pose: half its narrower
    // width, its height.
    const auto creature_for = [&](const std::string& template_name) -> const Model* {
        const std::string key = "creature:" + template_name;
        auto found = models.find(key);
        if (found == models.end()) {
            Model model;
            try {
                CharacterBounds bounds;
                const std::string name =
                    export_person(library, templates, template_name, out_dir / "people", log, &bounds);
                const SharedObjectTemplate& shared = templates.shared(template_name);
                const float width = std::min(bounds.max.x - bounds.min.x, bounds.max.z - bounds.min.z);
                const float radius = shared.collision_radius > 0 ? shared.collision_radius : std::max(0.3f, width / 2);
                const float height = shared.collision_height > 0 ? shared.collision_height : std::max(1.0f, bounds.max.y);
                add_creature_body(radius, height, model.collision);
                log << std::format("    body: radius {:.2f} m, height {:.2f} m\n", radius, height);
                model.file = out_name + "/people/" + name + ".gltf";
                model.creature = true;
            } catch (const std::exception& error) {
                log << std::format("  {}: {}\n", template_name, error.what());
            }
            found = models.emplace(key, std::move(model)).first;
        }
        return found->second.file.empty() ? nullptr : &found->second;
    };

    // A particle effect (steam, smoke, a campfire): described for the
    // client to draw, once per effect; nothing to collide with.
    const auto particles_for = [&](const std::string& source) -> const Model* {
        auto found = models.find(source);
        if (found == models.end()) {
            Model model;
            try {
                const std::string file = export_particle_effect(library, source, out_dir / "particles", log);
                model.file = out_name + "/particles/" + file;
                model.particles = true;
            } catch (const std::exception& error) {
                log << std::format("  {}: {}\n", source, error.what());
            }
            found = models.emplace(source, std::move(model)).first;
        }
        return found->second.file.empty() ? nullptr : &found->second;
    };

    std::set<std::string> placed_looks;  // look_key of every template placed
    // An outside floor's triangle (game space, placed) buried under the
    // terrain and too steep to stand on: a cave's skirt reaching down under
    // its hillside. Galaxies collides an outside floor only with characters
    // outside, who walk the terrain over it, and a floor is never a wall
    // there; ours would be one, through the rooms it cuts (the Darklighter
    // cave's sloped skirt walled off its first tunnel). Left out.
    std::optional<core::Heightfield> placed_ground;
    size_t buried_outside = 0;
    const auto buried_wall = [&](const std::array<Vec3, 3>& t) {
        const Vec3 u = t[1] - t[0], v = t[2] - t[0];
        const Vec3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
        const double length = std::sqrt(double(n.x) * n.x + double(n.y) * n.y + double(n.z) * n.z);
        if (length <= 0 || std::abs(n.y) / length >= std::cos(55 * std::numbers::pi / 180)) {
            return false;  // stood on (or degenerate)
        }
        if (city.use_nodes) return false;  // a structure on its own: no terrain
        if (!placed_ground) placed_ground = core::load_bake(city.bake);
        const double x = (t[0].x + t[1].x + t[2].x) / 3, y = (t[0].y + t[1].y + t[2].y) / 3,
                     z = (t[0].z + t[1].z + t[2].z) / 3;
        return placed_ground->height_at(x, z) - y > outside_floor_depth;
    };
    // An outside floor over a building's rooms (a house's flat outside floor
    // across its footprint, over its stairwell and cellar; a neighbor's yard
    // reaching in): left out there, for the same reason. Anchorhead's Rebel
    // cellar was capped by its neighbor's: walked over, dropped into at its
    // edge, its stairs never climbed back. Kept back till everything stands
    // (outside_floors); then a triangle over a room's floor lower than it is
    // split till its pieces are small, and each piece over one goes; the
    // rest stays.
    size_t over_rooms = 0;
    std::vector<std::array<Vec3, 3>> outside_floors;  // placed, buried ones left out
    // Which of them are a building's (cell 0's), whose drawn outside floors
    // (drawn_outsides) say where it's held up: those standing in the air over
    // the terrain go too (outside_floor_grounded, bug report 180).
    std::vector<bool> outside_floor_of_building;
    size_t floating_outside = 0;
    // Buildings' outsides as drawn (bug report 175), placed: kept back as
    // outside floors are, then each piece standing in a room's air left out.
    // Those wholly buried (every corner deeper under the terrain than
    // outside_floor_depth: a cave's rock inside its hill) are left out at once.
    size_t shell_buried = 0, shell_in_rooms = 0;
    std::vector<std::array<Vec3, 3>> shell_roofs, shell_walls;
    const auto buried_shell = [&](const std::array<Vec3, 3>& t) {
        if (city.use_nodes) return false;  // a structure on its own: no terrain
        if (!placed_ground) placed_ground = core::load_bake(city.bake);
        return std::all_of(t.begin(), t.end(), [&](const Vec3& v) {
            return placed_ground->height_at(v.x, v.z) - v.y > outside_floor_depth;
        });
    };
    const auto place = [&](const SnapshotNode& node, bool recruiter, int inside, int cell) -> bool {
        // Placed off the planet by a mistake in Galaxies' data (off_world):
        // left out. Its collision made World::top() on Tatooine 3,093 km.
        if (off_world(node.position)) {
            ++skipped["placed off the world"];
            log << std::format("  off the world: {} {} at ({}, {}, {})\n", node.id, node.template_name,
                               node.position.x, node.position.y, node.position.z);
            return false;
        }
        SharedObjectTemplate look;
        try {
            look = templates.shared(node.template_name);
        } catch (const std::exception& error) {
            ++skipped["template unreadable"];
            log << std::format("  {}: {}\n", node.template_name, error.what());
            return false;
        }
        const bool building = !look.portal_layout.empty();
        const std::string source = building ? look.portal_layout : look.appearance;
        if (source.empty()) {
            ++skipped["no appearance"];
            return false;
        }
        const std::string extension = std::filesystem::path(source).extension().string();
        if (!building && extension != ".apt" && extension != ".msh" && extension != ".lod" && extension != ".cmp" &&
            extension != ".sat" && extension != ".prt") {
            ++skipped["appearance " + extension];
            return false;
        }
        if (extension == ".prt" && std::filesystem::path(source).stem().string().starts_with("pt_sound")) {
            ++skipped["sound marker"];  // where a sound plays, drawn as a note in Galaxies' tools
            return false;
        }
        const Model* found = extension == ".sat"   ? creature_for(node.template_name)
                             : extension == ".prt" ? particles_for(source)
                                                   : model_for(source, building);
        if (found == nullptr) {
            ++skipped["model failed"];
            return false;
        }
        const Model& model = *found;
        const Placed p = placed(node);
        std::string marks = model.building    ? "\"building\": true, "
                            : model.creature ? "\"creature\": true, "
                            : model.particles ? "\"particles\": true, "
                            : recruiter      ? "\"recruiter\": true, "
                                             : "";
        if (inside >= 0) {
            marks += std::format("\"inside\": {}, \"cell\": {}, ", inside, cell);
        }
        if (node.parent_id == -2) {
            marks += "\"hub\": true, ";  // placed by a hub's [service] or [vendor], not the snapshot
        }
        objects << (placed_count == 0 ? "\n" : ",\n")
                << std::format("    {{\"template\": \"{}\", \"model\": \"{}\", {}\"position\": [{}, {}, {}], \"basis\": [{}, "
                               "{}, {}, {}, {}, {}, {}, {}, {}]}}",
                               node.template_name, model.file, marks, p.position.x, p.position.y, p.position.z,
                               p.basis[0], p.basis[1], p.basis[2], p.basis[3], p.basis[4], p.basis[5], p.basis[6],
                               p.basis[7], p.basis[8]);
        ++placed_count;
        placed_looks.insert(look_key(node.template_name));
        static const std::vector<std::array<Vec3, 3>> none;
        for (const auto* list : {&model.collision.solids, &model.collision.floors, &model.collision.walls,
                                 inside < 0 ? &model.stand_in : &none}) {
            for (size_t i = 0; i < list->size(); ++i) {
                const std::array<Vec3, 3> t{p.apply((*list)[i][0]), p.apply((*list)[i][1]), p.apply((*list)[i][2])};
                if (list == &model.collision.floors && i < model.outside_floors) {
                    if (buried_wall(t)) {
                        ++buried_outside;
                    } else {
                        outside_floors.push_back(t);
                        outside_floor_of_building.push_back(building);
                    }
                    continue;
                }
                collision.triangles.push_back({to_core(t[0]), to_core(t[1]), to_core(t[2])});
            }
        }
        for (const auto* list : {&model.shell.roofs, &model.shell.walls}) {
            for (const auto& s : *list) {
                const std::array<Vec3, 3> t{p.apply(s[0]), p.apply(s[1]), p.apply(s[2])};
                if (buried_shell(t)) {
                    ++shell_buried;
                } else {
                    (list == &model.shell.roofs ? shell_roofs : shell_walls).push_back(t);
                }
            }
        }
        if (inside < 0 && !model.stand_in.empty()) {
            ++stood_in;
        }
        const int first_room = int(room_shapes[area].size());
        for (const RoomShape& shape : model.room_shapes) {
            RoomShape& placed = room_shapes[area].emplace_back();
            placed.top = p.apply(Vec3{0, float(shape.top), 0}).y;
            for (const auto& t : shape.roof) {
                placed.roof.push_back({p.apply(t[0]), p.apply(t[1]), p.apply(t[2])});
            }
        }
        for (size_t i = 0; i < model.rooms.size(); ++i) {
            const auto& t = model.rooms[i];
            rooms[area].push_back({p.apply(t[0]), p.apply(t[1]), p.apply(t[2])});
            room_of[area].push_back(first_room + model.room_of[i]);
        }
        for (size_t i = 0; i < model.drawn_rooms.size(); ++i) {
            const auto& t = model.drawn_rooms[i];
            drawn_rooms[area].push_back({p.apply(t[0]), p.apply(t[1]), p.apply(t[2])});
            drawn_room_of[area].push_back(first_room + model.drawn_room_of[i]);
        }
        for (const auto& t : model.outside) {
            outsides[area].push_back({p.apply(t[0]), p.apply(t[1]), p.apply(t[2])});
        }
        for (const auto& t : model.drawn_outside) {
            drawn_outsides[area].push_back({p.apply(t[0]), p.apply(t[1]), p.apply(t[2])});
        }
        // Its lifts: each elevator cell's footprint, and its floors' heights
        // (vertices more than a metre apart in height are separate floors).
        for (const auto& cell : model.lifts) {
            core::Lift lift{1e30, 1e30, -1e30, -1e30, {}};
            std::vector<double> heights;
            for (const auto& t : cell) {
                for (const Vec3& corner : t) {
                    const Vec3 v = p.apply(corner);
                    lift.min_x = std::min(lift.min_x, double(v.x));
                    lift.max_x = std::max(lift.max_x, double(v.x));
                    lift.min_z = std::min(lift.min_z, double(v.z));
                    lift.max_z = std::max(lift.max_z, double(v.z));
                    heights.push_back(v.y);
                }
            }
            std::sort(heights.begin(), heights.end());
            for (size_t i = 0; i < heights.size();) {
                size_t j = i;
                double sum = 0;
                while (j < heights.size() && heights[j] - heights[i] < 1.0) {
                    sum += heights[j++];
                }
                lift.levels.push_back(sum / double(j - i));
                i = j;
            }
            if (lift.levels.size() >= 2) {
                lifts.push_back(std::move(lift));
            } else {
                ++skipped["lift with one floor"];
            }
        }
        return true;
    };

    for (const SnapshotNode& node : nodes) {
        const bool recruiter = node.parent_id == -1;
        // The snapshot's own (0), and a hub's: war terminals (-1), service
        // terminals (-2) and [place]s (-3).
        if (node.parent_id != 0 && node.parent_id != -1 && node.parent_id != -2 && node.parent_id != -3) {
            continue;
        }
        const int in_area = area_of(node);
        if (in_area < 0) {
            continue;
        }
        area = size_t(in_area);
        const int index = int(placed_count);
        if (!place(node, recruiter, -1, 0)) {
            continue;
        }
        // A building's furniture: in its cells, placed in building space
        // (its cells sit at its origin), moved with it.
        for (const SnapshotNode* cell : children[node.id]) {
            for (const SnapshotNode* item : children[cell->id]) {
                SnapshotNode world = *item;
                world.rotation = node.rotation * item->rotation;
                world.position = rotate(node.rotation, item->position) + node.position;
                furniture += place(world, false, index, cell->cell_index) ? 1 : 0;
            }
        }
        // Its doors: in their doorways, sliding open as Galaxies' door style
        // says when someone comes near (drawn only: doorways don't block).
        const SharedObjectTemplate& look = templates.shared(node.template_name);
        const Model* building = look.portal_layout.empty() ? nullptr : model_for(look.portal_layout, true);
        if (building == nullptr) {
            continue;
        }
        const Mat4 at = Mat4::from_rotation_translation(normalized(node.rotation), node.position);
        // A door: its model placed at `world` (SWG), sliding by `move` in its own space.
        const auto add_door = [&](const std::string& name, const std::string& file, int cell, const Mat4& world, Vec3 move,
                                  float open_time, float close_time, float radius) {
            const Placed p = placed(world);
            // The slide, from the door's own space to the world's (game).
            const Vec3 slide = to_gltf(transform_point(world, move) - transform_point(world, Vec3{}));
            objects << ",\n"
                    << std::format("    {{\"template\": \"door:{}\", \"model\": \"{}\", \"inside\": {}, \"cell\": {}, "
                                   "\"door\": {{\"slide\": [{}, {}, {}], \"open\": {}, \"close\": {}, \"radius\": {}}}, "
                                   "\"position\": [{}, {}, {}], \"basis\": [{}, {}, {}, {}, {}, {}, {}, {}, {}]}}",
                                   name, file, index, cell, slide.x, slide.y, slide.z, open_time, close_time, radius,
                                   p.position.x, p.position.y, p.position.z, p.basis[0], p.basis[1], p.basis[2],
                                   p.basis[3], p.basis[4], p.basis[5], p.basis[6], p.basis[7], p.basis[8]);
            ++placed_count;
            ++doors;
        };
        for (const Model::Door& door : building->doors) {
            const auto style = door_styles.find(door.style);
            if (style == door_styles.end() || style->second.appearance.empty()) {
                ++skipped["door style unknown"];
                continue;
            }
            const Model* model = model_for(style->second.appearance, false);
            if (model == nullptr) {
                ++skipped["door model failed"];
                continue;
            }
            add_door(door.style, model->file, door.cell, at * door.transform, style->second.move, style->second.open_time,
                     style->second.close_time, style->second.radius);
        }
        // And SWBFO's (the starport's back gates), in the outside's light.
        for (const Model::PatchedDoor& door : building->patched_doors) {
            add_door("swbfo_gate", door.file, 0, at * Mat4::from_rotation_translation({1, 0, 0, 0}, door.origin),
                     door.slide, door.open_time, door.close_time, door.radius);
        }
    }
    objects << "\n  ]";
    // Quest objects' looks no town places (a datapad, a bomb, a wreck's
    // engine): their models too, listed by template, for the client to put
    // where a quest's use step stands one (docs/LEGACY.md, 1b).
    size_t quest_models = 0;
    std::vector<std::string> wanted_looks;
    for (const CityExport& one : per_hub) {
        for (const std::string& look : quest_looks(one)) {
            if (std::find(wanted_looks.begin(), wanted_looks.end(), look) == wanted_looks.end()) {
                wanted_looks.push_back(look);
            }
        }
    }
    objects << ",\n  \"looks\": [";
    for (const std::string& look : wanted_looks) {
        if (placed_looks.contains(look_key(look))) continue;  // a town has it already
        SharedObjectTemplate shared;
        try {
            shared = templates.shared(look);
        } catch (const std::exception& error) {
            log << std::format("  quest look {}: {}\n", look, error.what());
            continue;
        }
        const std::string extension = std::filesystem::path(shared.appearance).extension().string();
        if (!shared.portal_layout.empty() || shared.appearance.empty() ||
            (extension != ".apt" && extension != ".msh" && extension != ".lod" && extension != ".cmp")) {
            log << std::format("  quest look {}: not a model ({})\n", look,
                               shared.portal_layout.empty() ? shared.appearance : shared.portal_layout);
            continue;
        }
        const Model* model = model_for(shared.appearance, false);
        if (model == nullptr) continue;
        objects << (quest_models == 0 ? "\n" : ",\n")
                << std::format("    {{\"template\": \"{}\", \"model\": \"{}\"}}", look, model->file);
        ++quest_models;
    }
    objects << (quest_models == 0 ? "]\n}\n" : "\n  ]\n}\n");
    log << std::format("{} quest object look(s) named, {} exported for no town has them\n", wanted_looks.size(),
                       quest_models);

    // The outside floors kept back, against every building's rooms.
    {
        std::vector<const std::array<Vec3, 3>*> all;
        for (const auto& area_rooms : rooms) {
            for (const auto& t : area_rooms) all.push_back(&t);
        }
        constexpr double cell = 16;  // m
        std::unordered_map<int64_t, std::vector<size_t>> grid;
        const auto key = [](int64_t i, int64_t j) { return (i << 32) ^ (j & 0xffffffff); };
        const auto span = [&](const std::array<Vec3, 3>& t, auto&& visit) {
            const double lo_x = std::min({t[0].x, t[1].x, t[2].x}), hi_x = std::max({t[0].x, t[1].x, t[2].x});
            const double lo_z = std::min({t[0].z, t[1].z, t[2].z}), hi_z = std::max({t[0].z, t[1].z, t[2].z});
            for (int64_t i = int64_t(std::floor(lo_x / cell)); i <= int64_t(std::floor(hi_x / cell)); ++i) {
                for (int64_t j = int64_t(std::floor(lo_z / cell)); j <= int64_t(std::floor(hi_z / cell)); ++j) {
                    visit(i, j);
                }
            }
        };
        for (size_t k = 0; k < all.size(); ++k) {
            span(*all[k], [&](int64_t i, int64_t j) { grid[key(i, j)].push_back(k); });
        }
        std::vector<size_t> seen;
        std::vector<std::array<Vec3, 3>> near;
        // The rooms' floors in the 16 m cells a triangle reaches into.
        const auto gather = [&](const std::array<Vec3, 3>& t) {
            seen.clear();
            span(t, [&](int64_t i, int64_t j) {
                if (const auto found = grid.find(key(i, j)); found != grid.end()) {
                    seen.insert(seen.end(), found->second.begin(), found->second.end());
                }
            });
            std::sort(seen.begin(), seen.end());
            seen.erase(std::unique(seen.begin(), seen.end()), seen.end());
            near.clear();
            for (const size_t k : seen) near.push_back(*all[k]);
        };
        // The buildings' drawn outside floors, filed as the rooms' are (what
        // holds a building's outside floor up off the terrain).
        std::vector<const std::array<Vec3, 3>*> all_drawn;
        for (const auto& area_drawn : drawn_outsides) {
            for (const auto& t : area_drawn) all_drawn.push_back(&t);
        }
        std::unordered_map<int64_t, std::vector<size_t>> drawn_grid;
        for (size_t k = 0; k < all_drawn.size(); ++k) {
            span(*all_drawn[k], [&](int64_t i, int64_t j) { drawn_grid[key(i, j)].push_back(k); });
        }
        std::vector<std::array<Vec3, 3>> near_drawn;
        const auto gather_drawn = [&](const std::array<Vec3, 3>& t) {
            seen.clear();
            span(t, [&](int64_t i, int64_t j) {
                if (const auto found = drawn_grid.find(key(i, j)); found != drawn_grid.end()) {
                    seen.insert(seen.end(), found->second.begin(), found->second.end());
                }
            });
            std::sort(seen.begin(), seen.end());
            seen.erase(std::unique(seen.begin(), seen.end()), seen.end());
            near_drawn.clear();
            for (const size_t k : seen) near_drawn.push_back(*all_drawn[k]);
        };
        if (!city.use_nodes && !placed_ground &&
            std::find(outside_floor_of_building.begin(), outside_floor_of_building.end(), true) !=
                outside_floor_of_building.end()) {
            placed_ground = core::load_bake(city.bake);
        }
        const auto terrain_height = [&](double x, double z) { return placed_ground->height_at(x, z); };
        for (size_t f = 0; f < outside_floors.size(); ++f) {
            const auto& t = outside_floors[f];
            gather(t);
            const std::vector<std::array<Vec3, 3>> left = outside_floor_left(t, near, &over_rooms);
            if (city.use_nodes || !outside_floor_of_building[f]) {
                for (const auto& piece : left) {
                    collision.triangles.push_back({to_core(piece[0]), to_core(piece[1]), to_core(piece[2])});
                }
                continue;
            }
            gather_drawn(t);
            for (const auto& kept : left) {
                for (const auto& piece : outside_floor_grounded(kept, near_drawn, terrain_height, &floating_outside)) {
                    collision.triangles.push_back({to_core(piece[0]), to_core(piece[1]), to_core(piece[2])});
                }
            }
        }
        // Buildings' roofs: floors outside, capping no room either.
        for (const auto& t : shell_roofs) {
            gather(t);
            for (const auto& piece : outside_floor_left(t, near, &shell_in_rooms)) {
                collision.triangles.push_back({to_core(piece[0]), to_core(piece[1]), to_core(piece[2])});
            }
        }
        for (const auto& t : shell_walls) {
            gather(t);
            for (const auto& piece : shell_wall_left(t, near, &shell_in_rooms)) {
                collision.triangles.push_back({to_core(piece[0]), to_core(piece[1]), to_core(piece[2])});
            }
        }
    }

    const std::filesystem::path objects_path = city.bake.string() + ".objects.json";
    std::ofstream(objects_path, std::ios::binary) << objects.str();
    core::save_map_collision(collision, core::map_collision_path(city.bake));
    core::save_lifts(lifts, core::lifts_path(city.bake));
    std::vector<core::TerrainHoles> patches;
    std::string holes_text;
    std::optional<core::Heightfield> ground;
    for (size_t i = 0; i < areas.size(); ++i) {
        if (city.use_nodes || (rooms[i].empty() && drawn_rooms[i].empty())) {
            continue;
        }
        if (!ground) {
            ground = core::load_bake(city.bake);
        }
        patches.push_back(room_terrain_holes(
            rooms[i], drawn_rooms[i], [&](double x, double z) { return ground->height_at(x, z); },
            site_room_depth, outsides[i], drawn_outsides[i], room_shapes[i], room_of[i], drawn_room_of[i]));
        holes_text += std::format("; {} {} x {}", areas[i].name, patches.back().width, patches.back().height);
    }
    if (!patches.empty()) {
        core::save_terrain_hole_patches(patches, city.bake.string() + ".holes");
    }
    log << std::format("placed {} objects ({} inside buildings, {} doors, {} models, {} colliding as drawn) in {} "
                       "town(s) in {}; {} collision triangles (outside floor left out: {} buried, {} pieces over "
                       "rooms, {} pieces in the air; buildings' outsides from {} m up: {} roof and {} wall "
                       "triangles, {} buried, {} pieces in rooms left out); {} lifts; terrain holes over the rooms{}\n",
                       placed_count, furniture, doors, models.size(), stood_in, areas.size(), out_dir.string(),
                       collision.triangles.size(), buried_outside, over_rooms, floating_outside, shell_least,
                       shell_roofs.size(), shell_walls.size(), shell_buried, shell_in_rooms, lifts.size(),
                       holes_text.empty() ? std::string(": none") : holes_text);
    for (const auto& [why, count] : skipped) {
        log << std::format("  not placed: {} ({})\n", why, count);
    }
    for (const auto& [kind, count] : collisions.skipped()) {
        log << std::format("  collision not read: {} ({})\n", kind, count);
    }
    for (const CityExport& one : per_hub) {
        export_people(library, one, out_dir, log);
    }
}

void export_hub_people(TreLibrary& library, const CityExport& city, std::ostream& log,
                       const HubClipProvider& bandit_clips) {
    if (!city.hub.empty()) {
        export_people(library, city, std::filesystem::path(city.bake.string() + "_city"), log, bandit_clips);
    }
}

std::vector<std::array<Vec3, 3>> outside_floor_left(const std::array<Vec3, 3>& whole,
                                                    const std::vector<std::array<Vec3, 3>>& rooms, size_t* dropped) {
    constexpr double under = 0.25;  // m a room's floor lies under the outside floor to count...
    constexpr double headroom = 2.0;  // ...and less than this (under it, room to walk: a filler, harmless)
    constexpr double piece = 0.5;   // m: the longest side a triangle is split down to
    struct Room {
        const std::array<Vec3, 3>* t;
        double lo_x, hi_x, lo_y, hi_y, lo_z, hi_z;
    };
    std::vector<Room> near;
    for (const auto& t : rooms) {
        near.push_back({&t, std::min({t[0].x, t[1].x, t[2].x}), std::max({t[0].x, t[1].x, t[2].x}),
                        std::min({t[0].y, t[1].y, t[2].y}), std::max({t[0].y, t[1].y, t[2].y}),
                        std::min({t[0].z, t[1].z, t[2].z}),
                        std::max({t[0].z, t[1].z, t[2].z})});
    }
    const auto side = [](double ax, double az, double bx, double bz, double px, double pz) {
        return (bx - ax) * (pz - az) - (bz - az) * (px - ax);
    };
    // Whether all of t stays; what stays of it goes into `kept` (t itself,
    // not its pieces, when none of them goes).
    std::vector<std::array<Vec3, 3>> kept;
    std::function<bool(const std::array<Vec3, 3>&)> keep = [&](const std::array<Vec3, 3>& t) -> bool {
        const double lo_x = std::min({t[0].x, t[1].x, t[2].x}), hi_x = std::max({t[0].x, t[1].x, t[2].x});
        const double lo_z = std::min({t[0].z, t[1].z, t[2].z}), hi_z = std::max({t[0].z, t[1].z, t[2].z});
        const double lo_y = std::min({t[0].y, t[1].y, t[2].y}), hi_y = std::max({t[0].y, t[1].y, t[2].y});
        const bool any = std::any_of(near.begin(), near.end(), [&](const Room& r) {
            return r.hi_x >= lo_x && r.lo_x <= hi_x && r.hi_z >= lo_z && r.lo_z <= hi_z && r.lo_y < hi_y - under &&
                   r.hi_y > lo_y - headroom;
        });
        if (!any) {
            kept.push_back(t);
            return true;
        }
        const auto flat = [](Vec3 a, Vec3 b) { return std::hypot(double(a.x - b.x), double(a.z - b.z)); };
        if (std::max({flat(t[0], t[1]), flat(t[1], t[2]), flat(t[2], t[0])}) > piece) {
            const Vec3 ab = (t[0] + t[1]) * 0.5f, bc = (t[1] + t[2]) * 0.5f, ca = (t[2] + t[0]) * 0.5f;
            const size_t from = kept.size();
            bool all = true;
            for (const std::array<Vec3, 3>& part : {std::array<Vec3, 3>{t[0], ab, ca}, std::array<Vec3, 3>{ab, t[1], bc},
                                                    std::array<Vec3, 3>{ca, bc, t[2]}, std::array<Vec3, 3>{ab, bc, ca}}) {
                all = keep(part) && all;
            }
            if (all) {
                kept.resize(from);
                kept.push_back(t);
            }
            return all;
        }
        const double cx = (t[0].x + t[1].x + t[2].x) / 3, cy = (t[0].y + t[1].y + t[2].y) / 3,
                     cz = (t[0].z + t[1].z + t[2].z) / 3;
        const bool over = std::any_of(near.begin(), near.end(), [&](const Room& r) {
            if (cx < r.lo_x || cx > r.hi_x || cz < r.lo_z || cz > r.hi_z) return false;
            const auto& q = *r.t;
            const double a = side(q[0].x, q[0].z, q[1].x, q[1].z, cx, cz);
            const double b = side(q[1].x, q[1].z, q[2].x, q[2].z, cx, cz);
            const double c = side(q[2].x, q[2].z, q[0].x, q[0].z, cx, cz);
            if (!((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0))) return false;
            const double h = plane_height(q, cx, cz);
            return h < cy - under && h > cy - headroom;
        });
        if (over) {
            if (dropped) ++*dropped;
            return false;
        }
        kept.push_back(t);
        return true;
    };
    keep(whole);
    return kept;
}

std::vector<std::array<Vec3, 3>> outside_floor_grounded(const std::array<Vec3, 3>& whole,
                                                        const std::vector<std::array<Vec3, 3>>& drawn,
                                                        const std::function<double(double, double)>& terrain_height,
                                                        size_t* dropped) {
    constexpr double piece = 1.0;        // m: the longest side a triangle is split down to
    constexpr double sample = 2.0;       // m between the terrain heights looked at (the bake's are 4 m apart)
    constexpr double drawn_under = 1.0;  // m a drawn floor may lie under it...
    constexpr double drawn_over = 0.5;   // ...or over it, and hold it up
    const auto side = [](double ax, double az, double bx, double bz, double px, double pz) {
        return (bx - ax) * (pz - az) - (bz - az) * (px - ax);
    };
    const auto flat = [](Vec3 a, Vec3 b) { return std::hypot(double(a.x - b.x), double(a.z - b.z)); };
    // Upright (no area seen from above): nothing to stand on, nothing to do.
    if (std::abs(side(whole[0].x, whole[0].z, whole[1].x, whole[1].z, whole[2].x, whole[2].z)) < 1e-9) {
        return {whole};
    }
    std::vector<std::array<Vec3, 3>> kept;
    using Near = std::vector<const std::array<Vec3, 3>*>;
    // Whether all of t stays; what stays of it goes into `kept` (t itself,
    // not its pieces, when none of them goes). `near`: the drawn floors that
    // could hold some of it up.
    std::function<bool(const std::array<Vec3, 3>&, const Near&)> keep = [&](const std::array<Vec3, 3>& t,
                                                                          const Near& near) -> bool {
        const double lo_x = std::min({t[0].x, t[1].x, t[2].x}), hi_x = std::max({t[0].x, t[1].x, t[2].x});
        const double lo_z = std::min({t[0].z, t[1].z, t[2].z}), hi_z = std::max({t[0].z, t[1].z, t[2].z});
        const double lo_y = std::min({t[0].y, t[1].y, t[2].y}), hi_y = std::max({t[0].y, t[1].y, t[2].y});
        Near under;
        for (const auto* q : near) {
            const auto& d = *q;
            if (std::max({d[0].x, d[1].x, d[2].x}) >= lo_x && std::min({d[0].x, d[1].x, d[2].x}) <= hi_x &&
                std::max({d[0].z, d[1].z, d[2].z}) >= lo_z && std::min({d[0].z, d[1].z, d[2].z}) <= hi_z &&
                std::max({d[0].y, d[1].y, d[2].y}) >= lo_y - drawn_under &&
                std::min({d[0].y, d[1].y, d[2].y}) <= hi_y + drawn_over) {
                under.push_back(q);
            }
        }
        // The floor over the terrain at points across it, about `sample` apart.
        const double longest = std::max({flat(t[0], t[1]), flat(t[1], t[2]), flat(t[2], t[0])});
        const int n = std::max(1, int(std::ceil(longest / sample)));
        bool all_low = true, all_high = true;
        for (int i = 0; i <= n; ++i) {
            for (int j = 0; i + j <= n; ++j) {
                const double u = double(i) / n, v = double(j) / n;
                const double x = t[0].x + (t[1].x - t[0].x) * u + (t[2].x - t[0].x) * v;
                const double y = t[0].y + (t[1].y - t[0].y) * u + (t[2].y - t[0].y) * v;
                const double z = t[0].z + (t[1].z - t[0].z) * u + (t[2].z - t[0].z) * v;
                const bool high = y - terrain_height(x, z) > outside_floor_float;
                all_low = all_low && !high;
                all_high = all_high && high;
            }
        }
        if (all_low) {
            kept.push_back(t);
            return true;
        }
        if (all_high && under.empty()) {
            if (dropped) ++*dropped;
            return false;
        }
        if (longest > piece) {
            const Vec3 ab = (t[0] + t[1]) * 0.5f, bc = (t[1] + t[2]) * 0.5f, ca = (t[2] + t[0]) * 0.5f;
            const size_t from = kept.size();
            bool all = true;
            for (const std::array<Vec3, 3>& part : {std::array<Vec3, 3>{t[0], ab, ca}, std::array<Vec3, 3>{ab, t[1], bc},
                                                    std::array<Vec3, 3>{ca, bc, t[2]}, std::array<Vec3, 3>{ab, bc, ca}}) {
                all = keep(part, under) && all;
            }
            if (all) {
                kept.resize(from);
                kept.push_back(t);
            }
            return all;
        }
        if (!all_high) {
            kept.push_back(t);  // a piece meeting the terrain somewhere
            return true;
        }
        const double cx = (t[0].x + t[1].x + t[2].x) / 3, cy = (t[0].y + t[1].y + t[2].y) / 3,
                     cz = (t[0].z + t[1].z + t[2].z) / 3;
        const bool held = std::any_of(under.begin(), under.end(), [&](const std::array<Vec3, 3>* q) {
            const auto& d = *q;
            const double a = side(d[0].x, d[0].z, d[1].x, d[1].z, cx, cz);
            const double b = side(d[1].x, d[1].z, d[2].x, d[2].z, cx, cz);
            const double c = side(d[2].x, d[2].z, d[0].x, d[0].z, cx, cz);
            if (!((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0))) return false;
            const double h = plane_height(d, cx, cz);
            return h >= cy - drawn_under && h <= cy + drawn_over;
        });
        if (!held) {
            if (dropped) ++*dropped;
            return false;
        }
        kept.push_back(t);
        return true;
    };
    Near near;
    for (const auto& d : drawn) near.push_back(&d);
    keep(whole, near);
    return kept;
}

BuildingShell building_shell(const StaticMesh& drawn) {
    constexpr float tiny = 0.01f;  // m2: a wall's sliver left out
    const float walkable = float(std::cos(55 * std::numbers::pi / 180));
    const float least = float(shell_least);
    BuildingShell shell;
    for (const StaticMesh::Part& part : drawn.parts) {
        const bool normals = part.normals.size() == part.positions.size();
        for (size_t i = 0; i + 2 < part.indices.size(); i += 3) {
            const uint32_t ia = part.indices[i], ib = part.indices[i + 1], ic = part.indices[i + 2];
            if (ia >= part.positions.size() || ib >= part.positions.size() || ic >= part.positions.size()) {
                continue;
            }
            const Vec3 a = to_gltf(part.positions[ia]);
            Vec3 b = to_gltf(part.positions[ib]), c = to_gltf(part.positions[ic]);
            if (std::max({a.y, b.y, c.y}) <= least) {
                continue;  // all under it: the outside floor's edge walls' (and the doorways')
            }
            Vec3 n = cross(b - a, c - a);
            const float area2 = length(n);
            if (area2 < 1e-6f) {
                continue;
            }
            // Facing out: its vertices' normals' way, else as Galaxies winds
            // a drawn face (the other way round from ours, once mirrored
            // into glTF space: as the stand-ins' solids turn).
            Vec3 out = n * -1.0f;
            if (normals) {
                const Vec3 drawn_way = to_gltf(part.normals[ia] + part.normals[ib] + part.normals[ic]);
                if (length(drawn_way) > 1e-3f) out = drawn_way;
            }
            if (dot(n, out) < 0) {
                std::swap(b, c);
                n = n * -1.0f;
            }
            const float up = n.y / area2;
            if (up <= -walkable) {
                continue;  // an underside: characters pass it
            }
            const bool roof = up >= walkable;
            // The part of it over shell_least: at most four corners, fanned.
            const Vec3 corners[3] = {a, b, c};
            Vec3 kept[4];
            int count = 0;
            for (int k = 0; k < 3; ++k) {
                const Vec3& p = corners[k];
                const Vec3& q = corners[(k + 1) % 3];
                if (p.y >= least) kept[count++] = p;
                if ((p.y >= least) != (q.y >= least)) kept[count++] = p + (q - p) * ((least - p.y) / (q.y - p.y));
            }
            for (int k = 1; k + 1 < count; ++k) {
                const std::array<Vec3, 3> t{kept[0], kept[k], kept[k + 1]};
                if (roof) {
                    shell.roofs.push_back(t);
                } else if (length(cross(t[1] - t[0], t[2] - t[0])) / 2 >= tiny) {
                    shell.walls.push_back(t);
                }
            }
        }
    }
    return shell;
}

std::vector<std::array<Vec3, 3>> shell_wall_left(const std::array<Vec3, 3>& whole,
                                                 const std::vector<std::array<Vec3, 3>>& rooms, size_t* dropped) {
    constexpr double headroom = 4.0;  // m over a room's floor its air reaches (a jump, a rocket jump's start)
    constexpr double piece = 0.5;     // m: the widest a piece is split down to...
    constexpr double rise = 1.0;      // ...and the tallest
    constexpr double aside = 0.3;     // m either side of a piece a room's floor is looked for
    struct Room {
        const std::array<Vec3, 3>* t;
        double lo_x, hi_x, lo_y, hi_y, lo_z, hi_z;
    };
    std::vector<Room> near;
    for (const auto& t : rooms) {
        near.push_back({&t, std::min({t[0].x, t[1].x, t[2].x}), std::max({t[0].x, t[1].x, t[2].x}),
                        std::min({t[0].y, t[1].y, t[2].y}), std::max({t[0].y, t[1].y, t[2].y}),
                        std::min({t[0].z, t[1].z, t[2].z}), std::max({t[0].z, t[1].z, t[2].z})});
    }
    const auto side = [](double ax, double az, double bx, double bz, double px, double pz) {
        return (bx - ax) * (pz - az) - (bz - az) * (px - ax);
    };
    // Whether a room's floor lies under (x, z), less than headroom under y.
    const auto in_room = [&](double x, double z, double y) {
        return std::any_of(near.begin(), near.end(), [&](const Room& r) {
            if (x < r.lo_x || x > r.hi_x || z < r.lo_z || z > r.hi_z || r.lo_y > y || r.hi_y < y - headroom) {
                return false;
            }
            const auto& q = *r.t;
            const double a = side(q[0].x, q[0].z, q[1].x, q[1].z, x, z);
            const double b = side(q[1].x, q[1].z, q[2].x, q[2].z, x, z);
            const double c = side(q[2].x, q[2].z, q[0].x, q[0].z, x, z);
            if (!((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0))) return false;
            const double h = plane_height(q, x, z);
            return h <= y && h > y - headroom;
        });
    };
    std::vector<std::array<Vec3, 3>> kept;
    std::function<bool(const std::array<Vec3, 3>&)> keep = [&](const std::array<Vec3, 3>& t) -> bool {
        const double lo_x = std::min({t[0].x, t[1].x, t[2].x}) - aside, hi_x = std::max({t[0].x, t[1].x, t[2].x}) + aside;
        const double lo_z = std::min({t[0].z, t[1].z, t[2].z}) - aside, hi_z = std::max({t[0].z, t[1].z, t[2].z}) + aside;
        const double lo_y = std::min({t[0].y, t[1].y, t[2].y}), hi_y = std::max({t[0].y, t[1].y, t[2].y});
        const bool any = std::any_of(near.begin(), near.end(), [&](const Room& r) {
            return r.hi_x >= lo_x && r.lo_x <= hi_x && r.hi_z >= lo_z && r.lo_z <= hi_z && r.lo_y <= hi_y &&
                   r.hi_y > lo_y - headroom;
        });
        if (!any) {
            kept.push_back(t);
            return true;
        }
        const auto flat = [](Vec3 a, Vec3 b) { return std::hypot(double(a.x - b.x), double(a.z - b.z)); };
        if (std::max({flat(t[0], t[1]), flat(t[1], t[2]), flat(t[2], t[0])}) > piece || hi_y - lo_y > rise) {
            const Vec3 ab = (t[0] + t[1]) * 0.5f, bc = (t[1] + t[2]) * 0.5f, ca = (t[2] + t[0]) * 0.5f;
            const size_t from = kept.size();
            bool all = true;
            for (const std::array<Vec3, 3>& part : {std::array<Vec3, 3>{t[0], ab, ca}, std::array<Vec3, 3>{ab, t[1], bc},
                                                    std::array<Vec3, 3>{ca, bc, t[2]}, std::array<Vec3, 3>{ab, bc, ca}}) {
                all = keep(part) && all;
            }
            if (all) {
                kept.resize(from);
                kept.push_back(t);
            }
            return all;
        }
        const Vec3 n = cross(t[1] - t[0], t[2] - t[0]);
        const double across = std::hypot(double(n.x), double(n.z));
        if (across < 1e-9) {
            kept.push_back(t);
            return true;
        }
        const double nx = n.x / across, nz = n.z / across;
        const double cx = (t[0].x + t[1].x + t[2].x) / 3.0, cy = (t[0].y + t[1].y + t[2].y) / 3.0,
                     cz = (t[0].z + t[1].z + t[2].z) / 3.0;
        if (in_room(cx + nx * aside, cz + nz * aside, cy) && in_room(cx - nx * aside, cz - nz * aside, cy)) {
            if (dropped) ++*dropped;
            return false;
        }
        kept.push_back(t);
        return true;
    };
    keep(whole);
    return kept;
}

double room_ceiling_at(const RoomShape& room, double x, double z, double floor) {
    double highest = -1e30;
    for (const auto& t : room.roof) {
        if (x < std::min({t[0].x, t[1].x, t[2].x}) || x > std::max({t[0].x, t[1].x, t[2].x}) ||
            z < std::min({t[0].z, t[1].z, t[2].z}) || z > std::max({t[0].z, t[1].z, t[2].z})) {
            continue;
        }
        const auto side = [&](const Vec3& a, const Vec3& b) { return (b.x - a.x) * (z - a.z) - (b.z - a.z) * (x - a.x); };
        const double a = side(t[0], t[1]), b = side(t[1], t[2]), c = side(t[2], t[0]);
        if (!((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0))) {
            continue;
        }
        const double h = plane_height(t, x, z);
        if (h > floor + 1.0) {
            highest = std::max(highest, h);
        }
    }
    return highest > -1e30 ? highest : room.top;
}

core::TerrainHoles room_terrain_holes(const std::vector<std::array<Vec3, 3>>& walked,
                                      const std::vector<std::array<Vec3, 3>>& drawn,
                                      const std::function<double(double, double)>& terrain_height,
                                      double keep_deeper,
                                      const std::vector<std::array<Vec3, 3>>& outside_walked,
                                      const std::vector<std::array<Vec3, 3>>& outside_drawn,
                                      const std::vector<RoomShape>& shapes,
                                      const std::vector<int>& walked_room,
                                      const std::vector<int>& drawn_room) {
    core::TerrainHoles holes;
    // Whether an outside floor's triangle is level enough to open the
    // terrain over (outside_floor_slope). The Darklighter cave's rock skirt
    // (54 degrees) lay 0.3 m under the hillside beside its ramp: the hole
    // over it, seen from below on the ramp, showed through the hill (bug
    // report 156).
    const double level_y = std::cos(outside_floor_slope * std::numbers::pi / 180);
    const auto level = [&](const std::array<Vec3, 3>& t) {
        const double e1x = t[1].x - t[0].x, e1y = t[1].y - t[0].y, e1z = t[1].z - t[0].z;
        const double e2x = t[2].x - t[0].x, e2y = t[2].y - t[0].y, e2z = t[2].z - t[0].z;
        const double nx = e1y * e2z - e1z * e2y, ny = e1z * e2x - e1x * e2z, nz = e1x * e2y - e1y * e2x;
        const double length = std::sqrt(nx * nx + ny * ny + nz * nz);
        return length > 1e-12 && std::abs(ny) / length >= level_y;
    };
    // The outsides' floors the terrain stands just over somewhere (the rest
    // needn't widen the patch), level ones only.
    const auto buried = [&](const std::vector<std::array<Vec3, 3>>& floors) {
        std::vector<std::array<Vec3, 3>> out;
        for (const auto& t : floors) {
            if (!level(t)) {
                continue;
            }
            const Vec3 mid{(t[0].x + t[1].x + t[2].x) / 3, (t[0].y + t[1].y + t[2].y) / 3,
                           (t[0].z + t[1].z + t[2].z) / 3};
            for (const Vec3& v : {t[0], t[1], t[2], mid}) {
                const double over = terrain_height(v.x, v.z) - v.y;
                if (over > 0.02 && over < outside_floor_depth) {
                    out.push_back(t);
                    break;
                }
            }
        }
        return out;
    };
    const std::vector<std::array<Vec3, 3>> outside_w = buried(outside_walked);
    const std::vector<std::array<Vec3, 3>> outside_d = buried(outside_drawn);
    if (walked.empty() && drawn.empty() && outside_w.empty() && outside_d.empty()) {
        return holes;
    }
    double lo_x = 1e30, lo_z = 1e30, hi_x = -1e30, hi_z = -1e30;
    for (const auto* rooms : {&walked, &drawn, &outside_w, &outside_d}) {
        for (const auto& t : *rooms) {
            for (const Vec3& v : t) {
                lo_x = std::min(lo_x, double(v.x)), hi_x = std::max(hi_x, double(v.x));
                lo_z = std::min(lo_z, double(v.z)), hi_z = std::max(hi_z, double(v.z));
            }
        }
    }
    holes.x0 = std::floor(lo_x) - 1;
    holes.z0 = std::floor(lo_z) - 1;
    holes.width = int(std::ceil((hi_x + 1 - holes.x0) / holes.cell));
    holes.height = int(std::ceil((hi_z + 1 - holes.z0) / holes.cell));
    holes.cells.assign(size_t(holes.width) * size_t(holes.height), 0);
    const auto side = [](double ax, double az, double bx, double bz, double px, double pz) {
        return (bx - ax) * (pz - az) - (bz - az) * (px - ax);
    };
    const auto mark = [&](const std::vector<std::array<Vec3, 3>>& rooms, const std::vector<int>& room_of,
                          bool walked_on) {
        for (size_t k = 0; k < rooms.size(); ++k) {
            const auto& t = rooms[k];
            const double x_lo = std::min({t[0].x, t[1].x, t[2].x}), x_hi = std::max({t[0].x, t[1].x, t[2].x});
            const double z_lo = std::min({t[0].z, t[1].z, t[2].z}), z_hi = std::max({t[0].z, t[1].z, t[2].z});
            for (int row = int((z_lo - holes.z0) / holes.cell); row <= int((z_hi - holes.z0) / holes.cell); ++row) {
                for (int column = int((x_lo - holes.x0) / holes.cell); column <= int((x_hi - holes.x0) / holes.cell);
                     ++column) {
                    const double px = holes.x0 + (column + 0.5) * holes.cell;
                    const double pz = holes.z0 + (row + 0.5) * holes.cell;
                    const double a = side(t[0].x, t[0].z, t[1].x, t[1].z, px, pz);
                    const double b = side(t[1].x, t[1].z, t[2].x, t[2].z, px, pz);
                    const double c = side(t[2].x, t[2].z, t[0].x, t[0].z, px, pz);
                    const bool center = (a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0);
                    if (keep_deeper > 0 && terrain_height(px, pz) > plane_height(t, px, pz) + keep_deeper) {
                        continue;  // deep under the hillside: the terrain over it stays
                    }
                    if (k < room_of.size() && room_of[k] >= 0 && size_t(room_of[k]) < shapes.size()) {
                        // Over the room's ceiling there (a cellar's): it shows nowhere in it.
                        const double ground = terrain_height(px, pz), floor = plane_height(t, px, pz);
                        const RoomShape& room = shapes[size_t(room_of[k])];
                        if (ground > room.top ||
                            (ground > floor + 1.0 && ground > room_ceiling_at(room, px, pz, floor))) {
                            continue;
                        }
                    }
                    if (center && walked_on) {
                        holes.set(column, row);
                    } else if ((center || square_meets_triangle(holes.x0 + column * holes.cell,
                                                                holes.z0 + row * holes.cell, holes.cell, t)) &&
                               terrain_height(px, pz) > plane_height(t, px, pz) + 0.02) {
                        holes.hide(column, row);  // the floor covers terrain under it
                    }
                }
            }
        }
    };
    mark(walked, walked_room, true);
    mark(drawn, drawn_room, false);
    // A building's drawn outside floor (a house's front step, a porch, a
    // walkway) the terrain stands just over: hidden by a cell's center only
    // (around them is the street, nothing to hide the terrain down to), and
    // only where it's shallow (a building set into a hillside keeps its
    // earth); taken away where it's walked on too. Beside the cloning centre
    // a house's step was 0.25 m under the street, which cut across it in the
    // rooms' holes' steps. Its walked floor alone cuts nothing: Galaxies'
    // outside floors reach past what's drawn (round the cloning centre's
    // front, under the street), and a hole there shows the sky through it.
    std::vector<bool> outside_drawn_at(holes.cells.size(), false);
    const auto mark_outside = [&](const std::vector<std::array<Vec3, 3>>& floors, bool walked_on) {
        for (const auto& t : floors) {
            const double x_lo = std::min({t[0].x, t[1].x, t[2].x}), x_hi = std::max({t[0].x, t[1].x, t[2].x});
            const double z_lo = std::min({t[0].z, t[1].z, t[2].z}), z_hi = std::max({t[0].z, t[1].z, t[2].z});
            for (int row = int((z_lo - holes.z0) / holes.cell); row <= int((z_hi - holes.z0) / holes.cell); ++row) {
                for (int column = int((x_lo - holes.x0) / holes.cell); column <= int((x_hi - holes.x0) / holes.cell);
                     ++column) {
                    const double px = holes.x0 + (column + 0.5) * holes.cell;
                    const double pz = holes.z0 + (row + 0.5) * holes.cell;
                    const double a = side(t[0].x, t[0].z, t[1].x, t[1].z, px, pz);
                    const double b = side(t[1].x, t[1].z, t[2].x, t[2].z, px, pz);
                    const double c = side(t[2].x, t[2].z, t[0].x, t[0].z, px, pz);
                    if (!((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0))) {
                        continue;
                    }
                    const double over = terrain_height(px, pz) - plane_height(t, px, pz);
                    if (over <= 0.02 || over >= outside_floor_depth) {
                        continue;
                    }
                    const size_t at = size_t(row) * size_t(holes.width) + size_t(column);
                    if (!walked_on) {
                        outside_drawn_at[at] = true;
                        holes.hide(column, row);
                    } else if (outside_drawn_at[at]) {
                        holes.set(column, row);
                    }
                }
            }
        }
    };
    mark_outside(outside_d, false);
    mark_outside(outside_w, true);
    return holes;
}

} // namespace swbfo::swg
