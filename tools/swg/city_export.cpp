#include "swg/city_export.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <ostream>
#include <queue>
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
#include "swbfo/core/quest_looks.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"

namespace swbfo::swg {

std::vector<std::string> named_npc_outfit(std::string_view look) {
    // SWGEmu's mobile/outfits/<name>_outfit.lua, piece by piece: each wearable's
    // mesh for the body's sex (a Rodian wears the human male's), its hair the
    // hair object's (hair_human_male_s23 is hum_m_hair_s23). Galaxies' Porcellus
    // has a dressed template of his own (shared_dressed_porcellus.iff), so he
    // isn't here (admin report 371: the bare shared_porcellus.iff stood naked).
    // Barada, Klaatu, Lord Hethrir and Mara Jade have bodies of their own
    // (barada.sat: his head, arms and body, bare skin) that Galaxies' server
    // dressed too (admin report 385: Barada stood naked in his garage).
    static const std::vector<std::pair<std::string_view, std::vector<std::string>>> outfits = {
        {"barada",
         {"appearance/mesh/shirt_s16_m.lmg", "appearance/mesh/pants_s08_m.lmg", "appearance/mesh/boots_s03_m.lmg",
          "appearance/mesh/belt_s01_m.lmg", "appearance/mesh/bandolier_s02_m.lmg"}},
        {"klaatu",
         {"appearance/mesh/vest_s05_m.lmg", "appearance/mesh/shirt_s09_m.lmg", "appearance/mesh/pants_s01_m.lmg",
          "appearance/mesh/shoes_s02_m.lmg"}},
        {"lord_hethrir", {"appearance/mesh/robe_s01_m.lmg", "appearance/mesh/shoes_s03_m.lmg"}},
        {"mara_jade", {"appearance/mesh/bodysuit_s15_f.lmg"}},
        {"huff_darklighter",
         {"appearance/mesh/shirt_s08_m.lmg", "appearance/mesh/pants_s12_m.lmg", "appearance/mesh/hum_m_hair_s23.lmg",
          "appearance/mesh/boots_s05_m.lmg", "appearance/mesh/belt_s04_m.lmg"}},
        {"kaja_orzee",
         {"appearance/mesh/hum_f_hair_s34.lmg", "appearance/mesh/dress_s31_f.lmg", "appearance/mesh/shoes_s08_f.lmg"}},
        {"loam_redge",
         {"appearance/mesh/hum_m_hair_s02.lmg", "appearance/mesh/robe_s12_m.lmg", "appearance/mesh/shoes_s01_m.lmg"}},
        {"reelo_baruk",
         {"appearance/mesh/shirt_s15_m.lmg", "appearance/mesh/pants_s01_m.lmg", "appearance/mesh/boots_s04_m.lmg",
          "appearance/mesh/jacket_s12_m.lmg"}},
    };
    std::string name = std::filesystem::path(std::string(look)).stem().string();
    if (name.starts_with("shared_")) {
        name = name.substr(7);
    }
    for (const auto& [who, meshes] : outfits) {
        if (who == name) {
            return meshes;
        }
    }
    return {};
}

bool walks_as_woman(std::string_view appearance, int gender) {
    // A species' body's file says its sex: a word "f" or "m" in its name.
    std::string stem = std::filesystem::path(std::string(appearance)).stem().string();
    for (size_t start = 0; start <= stem.size();) {
        const size_t end = std::min(stem.find('_', start), stem.size());
        const std::string_view word = std::string_view(stem).substr(start, end - start);
        if (word == "f" || word == "m") {
            return word == "f";
        }
        start = end + 1;
    }
    return gender == 1;  // a body of its own: its template's
}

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
    // A building's: the first this many of collision.solids are its
    // outside's extent (fit_to_drawn), which Galaxies collides only with
    // characters outside, as its outside floors.
    size_t outside_solids = 0;
    // A prop Galaxies gave no collision extent (a harvester's pipes, a junk
    // pile, a tent): its lowest-detail drawn mesh, as solids facing as drawn.
    // Collides where it's placed outdoors; furniture in a building's rooms
    // stays walked through.
    std::vector<std::array<Vec3, 3>> stand_in;
    // Where its floor-edge walls stood before fit_to_drawn put them on its
    // drawn walls: facing those, for bodies only (fit_to_drawn's `backs`).
    std::vector<std::array<Vec3, 3>> backs;
    std::vector<std::array<Vec3, 3>> rooms;  // a building's rooms' walked floors (every cell but the outside)
    std::vector<std::array<Vec3, 3>> drawn_rooms;  // and their drawn floors
    // A cave's rooms' floors carried over their drawn rock (extend_cave_floor),
    // apart from `rooms`: the terrain over them inside their rooms is taken
    // away (room_terrain_holes' `carried`), and nothing else of theirs.
    std::vector<std::array<Vec3, 3>> carried;
    // Its rooms' shapes (glTF space), and which of them each of those
    // triangles is in (room_terrain_holes' rooms).
    std::vector<RoomShape> room_shapes;
    std::vector<int> room_of, drawn_room_of, carried_of;
    std::vector<std::array<Vec3, 3>> outside;        // its outside's walked floor
    std::vector<std::array<Vec3, 3>> drawn_outside;  // and its drawn one (steps, porches, roofs)
    // A model's (no rooms) drawn floors, which hold its outside floors up
    // where it's placed outdoors (model_drawn_floors, admin report 287).
    std::vector<std::array<Vec3, 3>> drawn_floors;
    // A building's outside as drawn, from shell_least up (bug report 175):
    // what stops anyone over its outside floor's edge walls.
    BuildingShell shell;
    // A building's ways in from outside (its cell 0's passable portals),
    // glTF space: its outside's extent is left out in them.
    std::vector<std::vector<Vec3>> ways_in;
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
// server-spawned too. At their Height where the hub gives one, else (a NaN
// height here) export_city stands each where core::placed_floor says, on
// what the snapshot's objects make of the ground there: the rule a quest
// object with no height is drawn by, so a terminal or crate set on a town's
// raised floor isn't buried under it.
std::vector<SnapshotNode> recruiters(const CityExport& city) {
    std::vector<SnapshotNode> out;
    if (city.hub.empty()) {
        return out;
    }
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
        node.position = {float(x), float(section.number("Height", std::numeric_limits<double>::quiet_NaN())), float(z)};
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
// `bounds`, if given: its meshes' bounds in their bind pose. With `emotes`, a
// body of its own skeleton keeps that skeleton's emotes too, by their own
// names (Max Rebo's emt_play_organ): a cantina's scenery plays them.
std::string export_person(TreLibrary& library, ObjectTemplates& templates, const std::string& look,
                          const std::filesystem::path& people_dir, std::ostream& log,
                          CharacterBounds* bounds = nullptr,
                          const HubClipProvider& extra_clips = {}, bool emotes = false) {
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
    // A named theme-park person Galaxies dressed on its server (admin report
    // 371): what SWGEmu says it wore.
    if (request.meshes.empty()) {
        request.meshes = named_npc_outfit(look);
    }
    // A woman walks as one: by her body's file (hum_f.sat, aqualish_f_01.sat),
    // or by her template's gender where the body is her own (mara_jade.sat).
    const bool female = walks_as_woman(shared.appearance, shared.gender);
    const Skeleton skeleton = load_appearance_skeleton(library, shared.appearance);
    const SkeletalAppearance appearance = parse_skeletal_appearance(library.read(shared.appearance));
    std::string kind =
        appearance.skeletons.empty() ? "all_b" : std::filesystem::path(appearance.skeletons[0].path).stem().string();
    static std::vector<std::string> animations;  // every .ans in the archives, once
    if (animations.empty()) {
        for (const std::string& p : library.paths()) {
            if (p.starts_with("appearance/animation/") && p.ends_with(".ans")) animations.push_back(p);
        }
        std::sort(animations.begin(), animations.end());
    }
    // A body of its own build whose skeleton has no clips of its own moves by
    // the table its appearance names (its .lat): the people's (a Gamorrean,
    // Droopy McCool, a Gungan: all_m.lat), a protocol droid's, a chevin's
    // (Ephant Mon). Those fit its joints by name.
    const std::vector<uint8_t> sat = library.read(shared.appearance);
    const auto raw_has = [](std::span<const uint8_t> bytes, std::string_view text) {
        return std::search(bytes.begin(), bytes.end(), text.begin(), text.end()) != bytes.end();
    };
    constexpr std::string_view lat_dir = "appearance/lat/";
    std::vector<uint8_t> table;  // its .lat
    if (const auto at = std::search(sat.begin(), sat.end(), lat_dir.begin(), lat_dir.end()); at != sat.end()) {
        const std::string lat(at, std::find(at, sat.end(), uint8_t(0)));
        if (lat.ends_with(".lat") && library.contains(lat)) table = library.read(lat);
    }
    const bool own_build = kind != "all_b";
    const std::string own = "appearance/animation/" + kind + "_";
    if (const auto first = std::lower_bound(animations.begin(), animations.end(), own);
        first == animations.end() || !first->starts_with(own)) {
        for (const char* other : {"all_b", "droid_2", "protocol_droid", "chevin"}) {
            if (raw_has(table, std::format("appearance/animation/{}_", other))) {
                kind = other;
                break;
            }
        }
    }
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
        // A flier (a mynock, a bat, a moth, a kai-tok, a reptilian flier)
        // hovers in all its clips, Galaxies' hover and fly clips, which hold
        // its body up off the ground (the mynock's 1.8 m) by its root.
        // Admin report 293: a mynock's were never found (its idle idl_hover,
        // its walk loc_fly_slow), so they sat in their bind pose, sunk in
        // the sand to the wings, attacking and flinching with their additive
        // clips (cbt_attack_add, rea_get_hit_add), which hold nothing up.
        // A flier is as Galaxies' own animation table for it (the .lat its
        // appearance names) says: one standing in a hover, never breathing
        // on its feet (griffon.lat's kai-tok and perlek hover, while
        // griffon_ground.lat's stand). Its fall is its incapacitated clip,
        // which lies on the ground.
        const bool flier = !table.empty() && !raw_has(table, "stand_breathe") &&
                           (raw_has(table, "_idl_hover.ans") || raw_has(table, "_loc_hover.ans"));
        const auto hover = [&](std::initializer_list<std::string> candidates) {
            return flier ? first_existing(candidates) : std::string();
        };
        clips = {
            {"walk", either(hover({clip_prefix + "_loc_fly_slow.ans", clip_prefix + "_loc_fly.ans"}),
                            either(first_existing({clip_prefix + "_loc_walk.ans"}), named({"loc_move_slow"})))},
            {"run", either(hover({clip_prefix + "_loc_fly_fast.ans", clip_prefix + "_loc_fly.ans"}),
                           either(first_existing({clip_prefix + "_loc_run.ans"}), named({"loc_move_fast"})))},
            {"idle", either(hover({clip_prefix + "_idl_hover.ans", clip_prefix + "_loc_hover.ans"}),
                            either(either(first_existing({clip_prefix + "_idl_stand_breathe.ans"}), named({"idl_stand"})),
                                   // (A droid that floats: the bartender's idl_idle_hover, a probot's idl_normal.)
                                   either(named({"idl_idle"}), named({"idl_normal"}))))},
            {"sit", first_existing({clip_prefix + "_idl_kneel_breathe.ans", clip_prefix + "_idl_lie_breathe.ans"})},
            {"attack", either(hover({clip_prefix + "_cbt_hover_attack_light.ans",
                                     clip_prefix + "_cbt_hover_attack_heavy.ans"}),
                              either(either(first_existing({clip_prefix + "_cbt_stand_combat_attack_light.ans",
                                                            clip_prefix + "_cbt_stand_combat_attack_heavy.ans",
                                                            clip_prefix + "_cbt_attack_add.ans"}),
                                            named({"cbt_", "attack"})),
                                     named({"cbt_", "fire"})))},
            {"die", either(first_existing({clip_prefix + "_idl_incapacitated.ans",
                                           clip_prefix + "_incapacitated_idle.ans"}),
                           either(named({"incapacitated"}), first_existing({clip_prefix + "_idl_lie_breathe.ans"})))},
            // Flinching from a hit (the client plays it as damage lands).
            {"hit", either(hover({clip_prefix + "_rea_hover_get_hit_light.ans", clip_prefix + "_hover_get_hit_light.ans",
                                  clip_prefix + "_rea_hover_get_hit_medium.ans"}),
                           either(first_existing({clip_prefix + "_rea_stand_combat_get_hit_light.ans",
                                                  clip_prefix + "_rea_stand_get_hit_light.ans",
                                                  clip_prefix + "_rea_std_get_hit_light.ans"}),
                                  named({"get_hit"})))},
            // Special attacks (core/npc_special.h: a creature's poses 4 to
            // 6): Galaxies' special_1 and _2 and its ranged attack (a spit).
            {"special_1", either(hover({clip_prefix + "_cbt_hover_attack_special_1.ans"}),
                                 first_existing({clip_prefix + "_cbt_stand_combat_attack_special_1.ans"}))},
            {"special_2", either(hover({clip_prefix + "_cbt_hover_attack_special_2.ans"}),
                                 first_existing({clip_prefix + "_cbt_stand_combat_attack_special_2.ans"}))},
            {"ranged", either(hover({clip_prefix + "_cbt_hover_attack_ranged.ans"}),
                              first_existing({clip_prefix + "_cbt_attack_ranged.ans"}))},
        };
        const std::string emt = clip_prefix + "_emt_";
        for (auto it = std::lower_bound(animations.begin(), animations.end(), emt);
             emotes && it != animations.end() && it->starts_with(emt); ++it) {
            clips.emplace_back(std::filesystem::path(*it).stem().string().substr(kind.size() + 1), *it);
        }
    }
    for (const auto& [name, path] : clips) {
        if (!path.empty() && library.contains(path)) {
            request.clips.push_back(sample_animation(parse_keyframe_animation(library.read(path)), skeleton, name));
        }
    }
    if (kind == "all_b" && extra_clips) {
        // (A Dark Trooper's skeleton lacks joints they need: it fights with
        // Galaxies' clips alone.)
        try {
            auto extra = extra_clips(skeleton);
            request.clips.insert(request.clips.end(), std::make_move_iterator(extra.begin()),
                                 std::make_move_iterator(extra.end()));
        } catch (const std::exception& error) {
            if (own_build) {
                log << std::format("  person {}: no Battlefront clips: {}\n", request.name, error.what());
            } else {
                throw;
            }
        }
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
    log << std::format("  person {}: {} ({} worn{}{})\n", request.name, shared.appearance, request.meshes.size(), radius,
                       female ? ", a woman" : "");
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
    std::vector<std::string> scenery;  // the cantinas', who keep their emotes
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
    // The cantinas' scenery on this planet (game/cantinas/*.ini, next to
    // game/hubs/: [spot*]s' look, a person the client draws for itself):
    // drawn as the hub's people are.
    const std::filesystem::path cantinas = hubs_dir.parent_path() / "cantinas";
    if (std::filesystem::is_directory(cantinas)) {
        const auto unquoted = [](std::string s) {
            std::erase(s, '"');
            return s;
        };
        for (const auto& entry : std::filesystem::directory_iterator(cantinas)) {
            if (entry.path().extension() != ".ini") continue;
            const core::Ini layout = core::Ini::load(entry.path());
            const core::Ini::Section* cantina = layout.section("cantina");
            if (!cantina || unquoted(cantina->get("bake").value_or("")) != city.bake.filename().string()) continue;
            for (const core::Ini::Section& section : layout.sections()) {
                if (!section.name.starts_with("spot")) continue;
                if (const auto look = section.get("look")) {
                    scenery.push_back("object/mobile/shared_" + unquoted(*look) + ".iff");
                    add_look(scenery.back(), false);
                }
            }
        }
    }
    // Stage 12: companions (hatched creatures, assembled droids) are drawn as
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
                          is_bandit ? bandit_clips : HubClipProvider{},
                          std::find(scenery.begin(), scenery.end(), look) != scenery.end());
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

// A triangle and the way it faces (unit).
struct FacedTriangle {
    std::array<Vec3, 3> t;
    Vec3 n;
};

// A model's drawn triangles, each facing out: its vertices' normals' way,
// else as Galaxies winds a drawn face (the other way round from ours, once
// mirrored into glTF space), wound to face that way (building_shell's rule).
std::vector<FacedTriangle> drawn_faces(const StaticMesh& drawn) {
    std::vector<FacedTriangle> out;
    for (const StaticMesh::Part& part : drawn.parts) {
        const bool normals = part.normals.size() == part.positions.size();
        for (size_t i = 0; i + 2 < part.indices.size(); i += 3) {
            const uint32_t ia = part.indices[i], ib = part.indices[i + 1], ic = part.indices[i + 2];
            if (ia >= part.positions.size() || ib >= part.positions.size() || ic >= part.positions.size()) continue;
            const Vec3 a = to_gltf(part.positions[ia]);
            Vec3 b = to_gltf(part.positions[ib]), c = to_gltf(part.positions[ic]);
            Vec3 n = cross(b - a, c - a);
            if (length(n) < 1e-7f) continue;
            Vec3 way = n * -1.0f;
            if (normals) {
                const Vec3 drawn_way = to_gltf(part.normals[ia] + part.normals[ib] + part.normals[ic]);
                if (length(drawn_way) > 1e-3f) way = drawn_way;
            }
            if (dot(n, way) < 0) {
                std::swap(b, c);
                n = n * -1.0f;
            }
            out.push_back({{a, b, c}, normalized(n)});
        }
    }
    return out;
}

// Where along the segment from o by d (0..1) it meets triangle t, either side.
std::optional<float> segment_hits(Vec3 o, Vec3 d, const std::array<Vec3, 3>& t) {
    const Vec3 e1 = t[1] - t[0], e2 = t[2] - t[0];
    const Vec3 p = cross(d, e2);
    const float det = dot(e1, p);
    if (std::abs(det) < 1e-12f) return std::nullopt;
    const float inv = 1.0f / det;
    const Vec3 s = o - t[0];
    const float u = dot(s, p) * inv;
    if (u < -1e-5f || u > 1 + 1e-5f) return std::nullopt;
    const Vec3 q = cross(s, e1);
    const float v = dot(d, q) * inv;
    if (v < -1e-5f || u + v > 1 + 1e-5f) return std::nullopt;
    const float along = dot(e2, q) * inv;
    if (along < 0 || along > 1) return std::nullopt;
    return along;
}

// Triangles filed in 1 m cells, for the ones a short segment meets.
class TriangleIndex {
public:
    explicit TriangleIndex(const std::vector<FacedTriangle>& tris) : tris_(tris), stamp_(tris.size(), 0) {
        for (size_t i = 0; i < tris.size(); ++i) {
            Vec3 lo = tris[i].t[0], hi = tris[i].t[0];
            for (const Vec3& v : tris[i].t) {
                lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
                hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
            }
            const int64_t x0 = cell_of(lo.x), x1 = cell_of(hi.x), y0 = cell_of(lo.y), y1 = cell_of(hi.y);
            const int64_t z0 = cell_of(lo.z), z1 = cell_of(hi.z);
            if ((x1 - x0 + 1) * (y1 - y0 + 1) * (z1 - z0 + 1) > 20000) {
                big_.push_back(uint32_t(i));  // (a hull's 50 m faces: met by every segment)
                continue;
            }
            for (int64_t x = x0; x <= x1; ++x) {
                for (int64_t y = y0; y <= y1; ++y) {
                    for (int64_t z = z0; z <= z1; ++z) cells_[key(x, y, z)].push_back(uint32_t(i));
                }
            }
        }
    }
    // Each triangle the segment a..b meets: visit(index, where along it 0..1).
    template <class F>
    void each_hit(Vec3 a, Vec3 b, F&& visit) const {
        ++now_;
        const Vec3 d = b - a;
        const auto test = [&](uint32_t i) {
            if (stamp_[i] == now_) return;
            stamp_[i] = now_;
            if (const auto t = segment_hits(a, d, tris_[i].t)) visit(i, *t);
        };
        for (const uint32_t i : big_) test(i);
        const int64_t x0 = cell_of(std::min(a.x, b.x)), x1 = cell_of(std::max(a.x, b.x));
        const int64_t y0 = cell_of(std::min(a.y, b.y)), y1 = cell_of(std::max(a.y, b.y));
        const int64_t z0 = cell_of(std::min(a.z, b.z)), z1 = cell_of(std::max(a.z, b.z));
        for (int64_t x = x0; x <= x1; ++x) {
            for (int64_t y = y0; y <= y1; ++y) {
                for (int64_t z = z0; z <= z1; ++z) {
                    const auto found = cells_.find(key(x, y, z));
                    if (found == cells_.end()) continue;
                    for (const uint32_t i : found->second) test(i);
                }
            }
        }
    }

    // Whether any triangle lies within r of p.
    bool near(Vec3 p, float r) const {
        ++now_;
        const auto close = [&](uint32_t i) {
            if (stamp_[i] == now_) return false;
            stamp_[i] = now_;
            return length(closest_on(tris_[i].t, p) - p) <= r;
        };
        for (const uint32_t i : big_) {
            if (close(i)) return true;
        }
        for (int64_t x = cell_of(p.x - r); x <= cell_of(p.x + r); ++x) {
            for (int64_t y = cell_of(p.y - r); y <= cell_of(p.y + r); ++y) {
                for (int64_t z = cell_of(p.z - r); z <= cell_of(p.z + r); ++z) {
                    const auto found = cells_.find(key(x, y, z));
                    if (found == cells_.end()) continue;
                    for (const uint32_t i : found->second) {
                        if (close(i)) return true;
                    }
                }
            }
        }
        return false;
    }

private:
    // The point of triangle t nearest p (Ericson's, Real-Time Collision Detection 5.1.5).
    static Vec3 closest_on(const std::array<Vec3, 3>& t, Vec3 p) {
        const Vec3 a = t[0], b = t[1], c = t[2];
        const Vec3 ab = b - a, ac = c - a, ap = p - a;
        const float d1 = dot(ab, ap), d2 = dot(ac, ap);
        if (d1 <= 0 && d2 <= 0) return a;
        const Vec3 bp = p - b;
        const float d3 = dot(ab, bp), d4 = dot(ac, bp);
        if (d3 >= 0 && d4 <= d3) return b;
        const float vc = d1 * d4 - d3 * d2;
        if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
        const Vec3 cp = p - c;
        const float d5 = dot(ab, cp), d6 = dot(ac, cp);
        if (d6 >= 0 && d5 <= d6) return c;
        const float vb = d5 * d2 - d1 * d6;
        if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
        const float va = d3 * d6 - d5 * d4;
        if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
        const float denom = 1.0f / (va + vb + vc);
        return a + ab * (vb * denom) + ac * (vc * denom);
    }
    static int64_t cell_of(float v) { return int64_t(std::floor(v)); }
    static int64_t key(int64_t x, int64_t y, int64_t z) {
        return ((x & 0x1fffff) << 42) | ((y & 0x1fffff) << 21) | (z & 0x1fffff);
    }
    const std::vector<FacedTriangle>& tris_;
    std::unordered_map<int64_t, std::vector<uint32_t>> cells_;
    std::vector<uint32_t> big_;
    mutable std::vector<uint32_t> stamp_;
    mutable uint32_t now_ = 0;
};

// The solid pieces of a list of triangles (those sharing a corner, to the
// millimetre), each its triangles' indices.
std::vector<std::vector<size_t>> solid_pieces(const std::vector<std::array<Vec3, 3>>& solids) {
    const size_t n = solids.size();
    std::vector<size_t> parent(n);
    for (size_t i = 0; i < n; ++i) parent[i] = i;
    const auto root = [&](size_t i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    };
    std::unordered_map<std::string, size_t> corner_of;
    for (size_t i = 0; i < n; ++i) {
        for (const Vec3& v : solids[i]) {
            const std::string k =
                std::format("{} {} {}", std::lround(v.x * 1000), std::lround(v.y * 1000), std::lround(v.z * 1000));
            const auto [it, added] = corner_of.emplace(k, i);
            if (!added) parent[root(i)] = root(it->second);
        }
    }
    std::map<size_t, std::vector<size_t>> by_root;
    for (size_t i = 0; i < n; ++i) by_root[root(i)].push_back(i);
    std::vector<std::vector<size_t>> out;
    for (auto& [_, tris] : by_root) out.push_back(std::move(tris));
    return out;
}

// The part of a triangle under height `under`: at most four corners, fanned
// (building_shell's cut, the other way up).
std::vector<std::array<Vec3, 3>> part_under(const std::array<Vec3, 3>& t, float under) {
    if (std::max({t[0].y, t[1].y, t[2].y}) <= under) return {t};
    Vec3 kept[4];
    int count = 0;
    for (int k = 0; k < 3; ++k) {
        const Vec3& p = t[size_t(k)];
        const Vec3& q = t[size_t((k + 1) % 3)];
        if (p.y <= under) kept[count++] = p;
        if ((p.y <= under) != (q.y <= under)) kept[count++] = p + (q - p) * ((under - p.y) / (q.y - p.y));
    }
    std::vector<std::array<Vec3, 3>> out;
    for (int k = 1; k + 1 < count; ++k) out.push_back({kept[0], kept[k], kept[k + 1]});
    return out;
}

// Faces put on what's drawn, in fewer, bigger triangles off them by no more
// than `tolerance` (Garland and Heckbert's quadric edge collapses, each new
// corner within `tolerance` of the plane of every face it stands for). A
// patch's open edges move no more than that either (a corner on one goes
// only along it, and only if it's that close to straight there); a corner
// where three or more faces meet an edge stays. No face turns over (or past
// 45 degrees). Faces keep facing as they did.
std::vector<FacedTriangle> simplified(const std::vector<FacedTriangle>& faces, float tolerance) {
    // A sum of planes' squared distances: a2 ab ac ad b2 bc bd c2 cd d2.
    struct Quadric {
        double q[10] = {};
        void add_plane(double a, double b, double c, double d) {
            const double p[4] = {a, b, c, d};
            int k = 0;
            for (int i = 0; i < 4; ++i) {
                for (int j = i; j < 4; ++j) q[k++] += p[i] * p[j];
            }
        }
        Quadric& operator+=(const Quadric& o) {
            for (int k = 0; k < 10; ++k) q[k] += o.q[k];
            return *this;
        }
        double at(Vec3 v) const {
            const double x = v.x, y = v.y, z = v.z;
            return q[0] * x * x + 2 * q[1] * x * y + 2 * q[2] * x * z + 2 * q[3] * x + q[4] * y * y + 2 * q[5] * y * z +
                   2 * q[6] * y + q[7] * z * z + 2 * q[8] * z + q[9];
        }
    };
    // Corners welded to half a millimetre.
    std::vector<Vec3> pos;
    std::unordered_map<std::string, uint32_t> id_of;
    std::vector<std::array<uint32_t, 3>> tri;
    for (const FacedTriangle& f : faces) {
        std::array<uint32_t, 3> ids{};
        for (size_t k = 0; k < 3; ++k) {
            const Vec3& v = f.t[k];
            const std::string key =
                std::format("{} {} {}", std::lround(v.x * 2000), std::lround(v.y * 2000), std::lround(v.z * 2000));
            const auto [it, added] = id_of.emplace(key, uint32_t(pos.size()));
            if (added) pos.push_back(v);
            ids[k] = it->second;
        }
        if (ids[0] != ids[1] && ids[1] != ids[2] && ids[0] != ids[2]) tri.push_back(ids);
    }
    const size_t nv = pos.size();
    std::vector<Quadric> quad(nv);
    std::vector<std::vector<uint32_t>> faces_of(nv);
    std::unordered_map<uint64_t, int> uses;  // each edge's faces, at first
    const auto edge = [](uint32_t a, uint32_t b) { return a < b ? (uint64_t(a) << 32) | b : (uint64_t(b) << 32) | a; };
    std::vector<uint8_t> alive(tri.size(), 1);
    for (uint32_t f = 0; f < tri.size(); ++f) {
        const Vec3 a = pos[tri[f][0]], b = pos[tri[f][1]], c = pos[tri[f][2]];
        const Vec3 raw = cross(b - a, c - a);
        if (length(raw) < 1e-9f) {
            alive[f] = 0;
            continue;
        }
        const Vec3 n = normalized(raw);
        for (const uint32_t v : tri[f]) {
            quad[v].add_plane(n.x, n.y, n.z, -(double(n.x) * a.x + double(n.y) * a.y + double(n.z) * a.z));
            faces_of[v].push_back(f);
        }
        for (int k = 0; k < 3; ++k) ++uses[edge(tri[f][size_t(k)], tri[f][size_t((k + 1) % 3)])];
    }
    std::vector<uint8_t> locked(nv, 0), dead(nv, 0);  // locked: on an edge three or more faces meet
    for (const auto& [e, n] : uses) {
        if (n > 2) locked[e >> 32] = locked[e & 0xffffffffu] = 1;
    }
    const auto has = [&](uint32_t f, uint32_t w) { return tri[f][0] == w || tri[f][1] == w || tri[f][2] == w; };
    const auto faces_with = [&](uint32_t a, uint32_t b) {
        int n = 0;
        for (const uint32_t f : faces_of[a]) n += alive[f] && has(f, b);
        return n;
    };
    // A corner's neighbours along open edges (an edge one face has).
    const auto open_neighbours = [&](uint32_t v) {
        std::vector<uint32_t> out;
        for (const uint32_t f : faces_of[v]) {
            if (!alive[f]) continue;
            for (const uint32_t w : tri[f]) {
                if (w != v && std::find(out.begin(), out.end(), w) == out.end() && faces_with(v, w) == 1) out.push_back(w);
            }
        }
        return out;
    };
    std::vector<uint32_t> version(nv, 0);
    const double limit = double(tolerance) * double(tolerance);
    struct Candidate {
        double cost;
        uint32_t u, v, version_u, version_v;
        Vec3 at;
        bool operator<(const Candidate& o) const { return cost > o.cost; }  // (the cheapest on top)
    };
    std::priority_queue<Candidate> heap;
    // Where u and v may meet: at u (v moving), at v, or (inside the patch,
    // neither held) halfway.
    const auto targets = [&](uint32_t u, uint32_t v, Vec3 out[3]) {
        const int shared = faces_with(u, v);
        if (shared == 0 || shared > 2 || (locked[u] && locked[v])) return 0;
        int n = 0;
        if (shared == 1) {  // an open edge: one end goes to the other
            if (!locked[v]) out[n++] = pos[u];
            if (!locked[u]) out[n++] = pos[v];
            return n;
        }
        const bool open_u = !open_neighbours(u).empty(), open_v = !open_neighbours(v).empty();
        if ((open_u || locked[u]) && (open_v || locked[v])) return 0;  // (it would pinch the patch)
        if (open_u || locked[u]) {
            out[n++] = pos[u];
        } else if (open_v || locked[v]) {
            out[n++] = pos[v];
        } else {
            out[n++] = pos[u];
            out[n++] = pos[v];
            out[n++] = (pos[u] + pos[v]) * 0.5f;
        }
        return n;
    };
    const auto consider = [&](uint32_t u, uint32_t v) {
        Vec3 at[3];
        const int n = targets(u, v, at);
        Quadric q = quad[u];
        q += quad[v];
        for (int k = 0; k < n; ++k) {
            const double cost = q.at(at[k]);
            if (cost <= limit) heap.push({std::max(cost, 0.0), u, v, version[u], version[v], at[k]});
        }
    };
    for (uint32_t f = 0; f < tri.size(); ++f) {
        if (!alive[f]) continue;
        for (int k = 0; k < 3; ++k) consider(tri[f][size_t(k)], tri[f][size_t((k + 1) % 3)]);
    }
    std::vector<uint32_t> mark_u(nv, 0), mark_v(nv, 0);
    uint32_t stamp = 0;
    const auto same = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
    while (!heap.empty()) {
        const Candidate c = heap.top();
        heap.pop();
        const uint32_t u = c.u, v = c.v;
        if (dead[u] || dead[v] || version[u] != c.version_u || version[v] != c.version_v) continue;
        // Still a way they may meet (the patch round them changes as it goes).
        Vec3 allowed[3];
        const int n = targets(u, v, allowed);
        bool ok = false;
        for (int k = 0; k < n; ++k) ok = ok || same(allowed[k], c.at);
        if (!ok) continue;
        const int shared = faces_with(u, v);
        if (shared == 1) {
            // Along an open edge: the corner that goes, near enough the
            // straight line between its two open neighbours.
            const uint32_t going = same(c.at, pos[u]) ? v : u, staying = going == u ? v : u;
            const std::vector<uint32_t> along = open_neighbours(going);
            if (along.size() != 2) continue;
            const uint32_t other = along[0] == staying ? along[1] : along[0];
            if (other == staying || std::find(along.begin(), along.end(), staying) == along.end()) continue;
            const Vec3 a = pos[staying], b = pos[other], p = pos[going];
            const Vec3 ab = b - a;
            const float t = std::clamp(dot(p - a, ab) / std::max(dot(ab, ab), 1e-12f), 0.0f, 1.0f);
            if (length(a + ab * t - p) > tolerance) continue;
        }
        // The corners round both ends shared only by the faces on the edge
        // (else the collapse would fold the patch).
        ++stamp;
        for (const uint32_t f : faces_of[u]) {
            if (!alive[f]) continue;
            for (const uint32_t w : tri[f]) mark_u[w] = stamp;
        }
        int common = 0;
        for (const uint32_t f : faces_of[v]) {
            if (!alive[f]) continue;
            for (const uint32_t w : tri[f]) {
                if (w != u && w != v && mark_u[w] == stamp && mark_v[w] != stamp) {
                    mark_v[w] = stamp;
                    ++common;
                }
            }
        }
        if (common != shared) continue;
        bool turns = false;
        for (const uint32_t w : {u, v}) {
            for (const uint32_t f : faces_of[w]) {
                if (!alive[f] || (has(f, u) && has(f, v))) continue;
                Vec3 was[3], now[3];
                for (size_t k = 0; k < 3; ++k) {
                    was[k] = pos[tri[f][k]];
                    now[k] = tri[f][k] == u || tri[f][k] == v ? c.at : was[k];
                }
                const Vec3 n0 = cross(was[1] - was[0], was[2] - was[0]), n1 = cross(now[1] - now[0], now[2] - now[0]);
                if (length(n1) < 1e-7f || dot(normalized(n0), normalized(n1)) < 0.7071f) turns = true;
            }
        }
        if (turns) continue;
        for (const uint32_t f : faces_of[v]) {
            if (!alive[f]) continue;
            if (has(f, u)) {
                alive[f] = 0;
                continue;
            }
            for (uint32_t& w : tri[f]) {
                if (w == v) w = u;
            }
            faces_of[u].push_back(f);
        }
        pos[u] = c.at;
        quad[u] += quad[v];
        locked[u] = locked[u] | locked[v];
        dead[v] = 1;
        ++version[u];
        ++version[v];
        std::erase_if(faces_of[u], [&](uint32_t f) { return !alive[f]; });
        std::vector<uint32_t> round;
        for (const uint32_t f : faces_of[u]) {
            for (const uint32_t w : tri[f]) {
                if (w != u && std::find(round.begin(), round.end(), w) == round.end()) round.push_back(w);
            }
        }
        for (const uint32_t w : round) {
            ++version[w];  // (their open edges may have changed: candidates from before go stale)
        }
        for (const uint32_t w : round) {
            consider(u, w);
            for (const uint32_t f : faces_of[w]) {
                if (!alive[f]) continue;
                for (const uint32_t x : tri[f]) {
                    if (x != w && x != u) consider(w, x);
                }
            }
        }
    }
    std::vector<FacedTriangle> out;
    for (uint32_t f = 0; f < tri.size(); ++f) {
        if (!alive[f]) continue;
        const std::array<Vec3, 3> t{pos[tri[f][0]], pos[tri[f][1]], pos[tri[f][2]]};
        const Vec3 raw = cross(t[1] - t[0], t[2] - t[0]);
        if (length(raw) < 1e-9f) continue;
        out.push_back({t, normalized(raw)});
    }
    return out;
}

} // namespace

DrawnFit fit_to_drawn(std::vector<std::array<Vec3, 3>>& solids, std::vector<std::array<Vec3, 3>>& walls,
                      const StaticMesh& drawn_mesh, double under, std::vector<std::array<Vec3, 3>>* backs,
                      const std::vector<std::array<Vec3, 3>>* floors,
                      const std::vector<std::array<Vec3, 3>>* standing) {
    DrawnFit fit;
    const std::vector<FacedTriangle> drawn = drawn_faces(drawn_mesh);
    if (drawn.empty()) return fit;
    const TriangleIndex index(drawn);
    const float tolerance = float(drawn_fit_tolerance);
    const float facing = std::cos(float(std::numbers::pi) / 4);  // within 45 degrees
    // The signed distance along `dir` (unit) from s to the nearest drawn face
    // between `back` behind and `ahead` in front of it, facing within 45
    // degrees of `way`; none if there's none.
    const auto drawn_along = [&](Vec3 s, Vec3 dir, float back, float ahead, Vec3 way) -> std::optional<float> {
        std::optional<float> best;
        index.each_hit(s - dir * back, s + dir * ahead, [&](uint32_t i, float t) {
            if (dot(drawn[i].n, way) < facing) return;
            const float u = -back + t * (back + ahead);
            if (!best || std::abs(u) < std::abs(*best)) best = u;
        });
        return best;
    };
    // Whether a drawn face is one core::World stops a body at: steeper than
    // it stands one on (drawn_fit_wall_slope), up or down. A floor-edge wall
    // goes only for those: one gentler is a floor to it, walked up and
    // never a wall (admin report 282: the Darklighter cave's 48-degree rock
    // took a piece's place at its first tunnel's edge, and its back panel,
    // facing out, shut in whoever walked up the rock behind it).
    const float wall_y = float(std::cos(drawn_fit_wall_slope * std::numbers::pi / 180));
    const auto stops = [&](const FacedTriangle& f) { return std::abs(f.n.y) < wall_y; };
    const auto wall_along = [&](Vec3 s, Vec3 dir, float back, float ahead, Vec3 way) -> std::optional<float> {
        std::optional<float> best;
        index.each_hit(s - dir * back, s + dir * ahead, [&](uint32_t i, float t) {
            if (dot(drawn[i].n, way) < facing || !stops(drawn[i])) return;
            const float u = -back + t * (back + ahead);
            if (!best || std::abs(u) < std::abs(*best)) best = u;
        });
        return best;
    };
    // The floors, to find a doorway over, and the collision as it was, to
    // find where none stood (claims below).
    std::vector<FacedTriangle> floor_faces, before;
    if (floors != nullptr && !floors->empty()) {
        for (const auto& t : *floors) floor_faces.push_back({t, Vec3{0, 1, 0}});
        for (const auto* group : {&solids, &walls}) {
            for (const auto& t : *group) before.push_back({t, Vec3{0, 1, 0}});
        }
        if (standing != nullptr) {
            for (const auto& t : *standing) before.push_back({t, Vec3{0, 1, 0}});
        }
    }
    const TriangleIndex floor_index(floor_faces), before_index(before);

    // Pieces taken away (or kept, with drawn faces in front of them), each
    // facing the way the drawn faces put in their place face, and how far
    // along that way (from them) they may be: from `back` behind to `ahead`
    // in front.
    struct Gone {
        float back, ahead;
        bool both_ways;  // a wall's: stopped bodies from either side
    };
    std::vector<FacedTriangle> gone;
    std::vector<Gone> gone_reach;
    // Samples on a triangle: its middle and its corners a sixth of the way in.
    const auto samples = [](const std::array<Vec3, 3>& t) {
        const Vec3 m = (t[0] + t[1] + t[2]) * (1.0f / 3);
        return std::array<Vec3, 4>{m, t[0] + (m - t[0]) * 0.15f, t[1] + (m - t[1]) * 0.15f, t[2] + (m - t[2]) * 0.15f};
    };

    // Solids: each piece's triangles facing out (a closed piece wound in, as
    // some test boxes are, turned). One standing in front of what's drawn
    // somewhere (proud), and drawn all over (somewhere within the band at
    // every sample), goes whole, the drawn faces it covered put in its
    // place; one over nothing drawn in places too (a doorway's or a yard's),
    // in quarters down to a metre, the quarters drawn all over going. One
    // only on or inside what's drawn stays, the drawn faces in front of it
    // added (what's drawn stops shots and bodies first). A piece mostly
    // over nothing drawn (a box round a mast, a fence or a frame) stays as
    // it is: holes in it where something's drawn near would be worse than
    // either.
    if (!solids.empty()) {
        constexpr float most = 1.0f;  // m: a piece's longest side, split no further
        constexpr float spacing = 0.5f;  // m between samples
        const float band = float(drawn_fit_solid_band);
        // A triangle's samples, each its sub-triangle's middle on a grid
        // `spacing` across (at least four, at most 24 x 24).
        const auto grid = [&](const std::array<Vec3, 3>& t, const auto& visit) {
            const float longest = std::max({length(t[1] - t[0]), length(t[2] - t[1]), length(t[0] - t[2])});
            const int n = std::clamp(int(std::ceil(longest / spacing)), 2, 24);
            const Vec3 e1 = t[1] - t[0], e2 = t[2] - t[0];
            const float f = 1.0f / float(n);
            for (int u = 0; u < n; ++u) {
                for (int v = 0; u + v < n; ++v) {
                    visit(t[0] + e1 * ((float(u) + 1.0f / 3) * f) + e2 * ((float(v) + 1.0f / 3) * f));
                    if (u + v + 1 < n) visit(t[0] + e1 * ((float(u) + 2.0f / 3) * f) + e2 * ((float(v) + 2.0f / 3) * f));
                }
            }
        };
        // Each sample: on what's drawn, in front of it (proud), inside it, or
        // none of those: over air beside what's drawn (`open`: nothing drawn
        // behind it, any way, within `deep`, nor somewhere `aside` from it,
        // as beside a house's leaning corner) or over something drawn deeper
        // in or round it (a doorway's, a recess's, a window's: `none`).
        constexpr float deep = 3.0f, aside = 1.0f;  // m
        struct Counts {
            int none = 0, open = 0, on = 0, proud = 0, inside = 0;
            int all() const { return none + open + on + proud + inside; }
        };
        const auto classify = [&](const std::array<Vec3, 3>& t, Vec3 n) {
            Counts c;
            const Vec3 t1 = normalized(t[1] - t[0]), t2 = cross(n, t1);
            const auto behind = [&](Vec3 s) {
                bool hit = false;
                index.each_hit(s + n * band, s - n * deep, [&](uint32_t, float) { hit = true; });
                return hit;
            };
            grid(t, [&](Vec3 s) {
                const std::optional<float> u = drawn_along(s, n, band, band, n);
                if (u) {
                    (*u < -tolerance ? c.proud : *u > tolerance ? c.inside : c.on) += 1;
                    return;
                }
                const bool round = behind(s) || (behind(s + t1 * aside) && behind(s - t1 * aside) &&
                                                 behind(s + t2 * aside) && behind(s - t2 * aside));
                (round ? c.none : c.open) += 1;
            });
            return c;
        };
        std::vector<std::array<Vec3, 3>> kept;
        for (const std::vector<size_t>& piece : solid_pieces(solids)) {
            double volume = 0;
            for (const size_t i : piece) volume += dot(solids[i][0], cross(solids[i][1], solids[i][2])) / 6.0;
            const bool inward = volume < 0;
            std::vector<Vec3> normals(piece.size());
            std::vector<bool> flat(piece.size(), true);  // (no area: kept as it is)
            std::vector<Counts> counts(piece.size());
            int none = 0, all = 0;
            for (size_t k = 0; k < piece.size(); ++k) {
                const std::array<Vec3, 3>& t = solids[piece[k]];
                const Vec3 raw = cross(t[1] - t[0], t[2] - t[0]);
                if (length(raw) < 1e-7f) continue;
                normals[k] = normalized(raw) * (inward ? -1.0f : 1.0f);
                flat[k] = false;
                counts[k] = classify(t, normals[k]);
                none += counts[k].none + counts[k].open;
                all += counts[k].all();
            }
            if (none * 2 >= all) {
                for (const size_t i : piece) kept.push_back(solids[i]);
                continue;
            }
            for (size_t k = 0; k < piece.size(); ++k) {
                const std::array<Vec3, 3>& whole = solids[piece[k]];
                if (flat[k]) {
                    kept.push_back(whole);
                    continue;
                }
                const Vec3 n = normals[k];
                // A piece of it: kept whole (true) or what's kept of it added.
                std::vector<std::array<Vec3, 3>> out;
                const auto take = [&](const std::array<Vec3, 3>& t) {
                    gone.push_back({t, n});
                    gone_reach.push_back({band, band, false});
                    ++fit.solid_pieces;
                    return false;
                };
                // (Kept: what's drawn in front of it, more than the tolerance, added.)
                const auto keep = [&](const std::array<Vec3, 3>& t, Counts c) {
                    if (c.inside * 50 >= c.all() && c.inside > 0) {
                        gone.push_back({t, n});
                        gone_reach.push_back({band, -tolerance, false});
                    }
                    return true;
                };
                const std::function<bool(const std::array<Vec3, 3>&, Counts)> settle =
                    [&](const std::array<Vec3, 3>& t, Counts c) {
                        const int samples_all = c.all();
                        if (c.proud == 0 || c.proud * 50 < samples_all) return keep(t, c);  // (but a speck)
                        if (c.none == 0) return take(t);
                        const float longest = std::max({length(t[1] - t[0]), length(t[2] - t[1]), length(t[0] - t[2])});
                        if (longest > most) {
                            const Vec3 ab = (t[0] + t[1]) * 0.5f, bc = (t[1] + t[2]) * 0.5f, ca = (t[2] + t[0]) * 0.5f;
                            const std::array<Vec3, 3> four[4] = {{t[0], ab, ca}, {ab, t[1], bc}, {ca, bc, t[2]}, {ab, bc, ca}};
                            bool whole_kept[4];
                            const size_t before = out.size();
                            for (int q = 0; q < 4; ++q) whole_kept[q] = settle(four[q], classify(four[q], n));
                            if (whole_kept[0] && whole_kept[1] && whole_kept[2] && whole_kept[3] && out.size() == before) {
                                return true;
                            }
                            for (int q = 0; q < 4; ++q) {
                                if (whole_kept[q]) out.push_back(four[q]);
                            }
                            return false;
                        }
                        if (c.none * 4 <= samples_all) return take(t);
                        return keep(t, c);
                    };
                const size_t gone_before = gone.size(), taken_before = fit.solid_pieces;
                if (settle(whole, counts[k])) {
                    kept.push_back(whole);
                    continue;
                }
                // Left in more pieces than one every 2 m2 or so (a box round a
                // lattice or a frame, over what's drawn and the gaps in it at
                // every turn): as it was, holes in it worse than its standing off.
                const double area = 0.5 * length(cross(whole[1] - whole[0], whole[2] - whole[0]));
                if (double(out.size()) > 8 + area / 2) {
                    gone.resize(gone_before);
                    gone_reach.resize(gone_before);
                    fit.solid_pieces = taken_before;
                    keep(whole, counts[k]);
                    kept.push_back(whole);
                    continue;
                }
                for (const auto& t : out) {
                    // As it was wound (a piece wound in stays wound in).
                    kept.push_back(t);
                }
            }
        }
        solids = std::move(kept);
    }

    // Floor-edge walls (add_floor_collision's: four triangles, both ways),
    // in pieces 0.5 m across and high, from their foot up.
    struct Edge {
        size_t first;  // its four triangles in `walls`
        Vec3 p, along, up, m;  // its foot's start, its foot's run, its height, across it (level)
        int columns, rows;
        std::vector<uint8_t> gone;  // by column, then row
        std::vector<int8_t> back;   // likewise: the side the drawn wall a piece went for was on (+1 along m, -1 against)
        std::vector<float> depth;   // likewise: how far off it that drawn wall was, at the most
        int room = 0;               // the side its floor is on (+1 along m, -1 against), 0 if not known
    };
    std::vector<Edge> edges;
    std::vector<std::array<Vec3, 3>> other_walls;  // (not an edge's: as they are)
    constexpr float step = 0.5f;
    const float wall_band = float(drawn_fit_wall_band), lean = float(drawn_fit_lean);
    // A piece of an edge: its two triangles (facing one way), its middle and
    // its corners a sixth of the way in.
    const auto edge_piece = [](const Edge& e, int c, int r, std::array<Vec3, 3>& lower, std::array<Vec3, 3>& upper,
                               Vec3 at[5]) {
        const Vec3 cp = e.p + e.along * (float(c) / float(e.columns)), cq = e.p + e.along * (float(c + 1) / float(e.columns));
        const float f0 = float(r) / float(e.rows), f1 = float(r + 1) / float(e.rows);
        lower = {cp + e.up * f0, cq + e.up * f0, cq + e.up * f1};
        upper = {cp + e.up * f0, cq + e.up * f1, cp + e.up * f1};
        at[0] = (cp + cq) * 0.5f + e.up * ((f0 + f1) * 0.5f);
        const Vec3 corners[4] = {lower[0], lower[1], lower[2], upper[2]};
        for (int k = 0; k < 4; ++k) at[k + 1] = corners[k] + (at[0] - corners[k]) * 0.15f;
    };
    {
        const auto same = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
        size_t i = 0;
        for (; i + 3 < walls.size(); i += 4) {
            const Vec3 p = walls[i][0], q = walls[i][1];
            const float height = walls[i][2].y - q.y;
            const bool edge = same(walls[i + 1][0], p) && same(walls[i + 2][0], p) && same(walls[i + 3][0], p) &&
                              height > 0 && walls[i][2].x == q.x && walls[i][2].z == q.z;
            const Vec3 level{q.x - p.x, 0, q.z - p.z};
            if (!edge || length(level) < 1e-3f) {
                for (size_t k = 0; k < 4; ++k) other_walls.push_back(walls[i + k]);
                continue;
            }
            Edge e{i, p, q - p, Vec3{0, height, 0}, normalized(Vec3{level.z, 0, -level.x}),
                   std::max(1, int(std::ceil(length(level) / step))), std::max(1, int(std::ceil(height / step))), {}};
            e.gone.assign(size_t(e.columns * e.rows), 0);
            e.back.assign(size_t(e.columns * e.rows), 0);
            e.depth.assign(size_t(e.columns * e.rows), 0);
            if (!floor_faces.empty()) {
                // Its floor's side: floor just off its foot's middle, at its
                // height, on one side only.
                bool on[2] = {false, false};
                const Vec3 foot = p + (q - p) * 0.5f;
                for (int k = 0; k < 2; ++k) {
                    const Vec3 at = foot + e.m * (k == 0 ? 0.15f : -0.15f);
                    floor_index.each_hit(at + Vec3{0, 0.05f, 0}, at - Vec3{0, 0.05f, 0}, [&](uint32_t, float) { on[k] = true; });
                }
                e.room = on[0] == on[1] ? 0 : on[0] ? 1 : -1;
            }
            for (int c = 0; c < e.columns; ++c) {
                float side = 0;  // the side its foot went for (+1 along m, -1 against), 0 if it stayed
                for (int r = 0; r < e.rows; ++r) {
                    std::array<Vec3, 3> lower, upper;
                    Vec3 at[5];
                    edge_piece(e, c, r, lower, upper, at);
                    float went = 0;
                    for (const float s : {1.0f, -1.0f}) {
                        if (side != 0 && s != side) continue;
                        const float reach = side != 0 ? lean : wall_band;
                        float farthest = -1e30f;
                        bool backed = true;
                        for (int k = 0; k < 5 && backed; ++k) {
                            const std::optional<float> u = wall_along(at[k], e.m * s, tolerance, reach, e.m * -s);
                            backed = u.has_value();
                            if (u) farthest = std::max(farthest, *u);
                        }
                        if (backed && farthest > tolerance) {
                            went = s;
                            e.depth[size_t(c * e.rows + r)] = farthest;
                            gone.push_back({lower, e.m * -s});
                            gone.push_back({upper, e.m * -s});
                            gone_reach.push_back({tolerance, reach, true});
                            gone_reach.push_back({tolerance, reach, true});
                            break;
                        }
                    }
                    if (r == 0) side = went;
                    if (went != 0) {
                        e.gone[size_t(c * e.rows + r)] = 1;
                        e.back[size_t(c * e.rows + r)] = int8_t(went);
                        ++fit.wall_pieces;
                    }
                }
            }
            edges.push_back(std::move(e));
        }
        for (; i < walls.size(); ++i) other_walls.push_back(walls[i]);
    }

    // The drawn triangles put in their place: each facing one of them, within
    // its reach (sampled at its middle, its corners and every half meter).
    // One that also reaches, a body's height or less over `floors`, where no
    // piece went (a tent's front over its door, which no collision shut), is
    // cut in quarters down to half a metre and put in only where it faces
    // one: no doorway shuts that was open.
    std::vector<FacedTriangle> added;
    std::vector<bool> added_both_ways;
    if (!gone.empty()) {
        const TriangleIndex gone_index(gone);
        float farthest = 0;
        for (const Gone& g : gone_reach) farthest = std::max({farthest, g.back, g.ahead});
        Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
        for (const FacedTriangle& g : gone) {
            for (const Vec3& v : g.t) {
                lo = {std::min(lo.x, v.x - farthest), std::min(lo.y, v.y - farthest), std::min(lo.z, v.z - farthest)};
                hi = {std::max(hi.x, v.x + farthest), std::max(hi.y, v.y + farthest), std::max(hi.z, v.z + farthest)};
            }
        }
        const float doorway = float(drawn_fit_doorway);
        for (const FacedTriangle& f : drawn) {
            const auto outside = [&](int k) {
                const auto coord = [&](const Vec3& v) { return k == 0 ? v.x : k == 1 ? v.y : v.z; };
                const float l = k == 0 ? lo.x : k == 1 ? lo.y : lo.z, h = k == 0 ? hi.x : k == 1 ? hi.y : hi.z;
                return std::max({coord(f.t[0]), coord(f.t[1]), coord(f.t[2])}) < l ||
                       std::min({coord(f.t[0]), coord(f.t[1]), coord(f.t[2])}) > h;
            };
            if (outside(0) || outside(1) || outside(2)) continue;
            bool both_ways = false;
            // Whether a gone piece faces s within its reach (and both_ways if a wall's).
            const auto probe = [&](Vec3 s) {
                bool taken = false;
                gone_index.each_hit(s - f.n * farthest, s + f.n * farthest, [&](uint32_t i, float t) {
                    if (taken || dot(gone[i].n, f.n) < facing) return;
                    // A wall's piece only for a face that stops a body (above).
                    if (gone_reach[i].both_ways && !stops(f)) return;
                    // How far along f.n the piece is from the drawn face.
                    const float u = -farthest + t * 2 * farthest;
                    if (u < -gone_reach[i].back - 1e-4f || u > gone_reach[i].ahead + 1e-4f) return;
                    if (u > 0.01f) {
                        // Not if something else drawn stands between (a wall's
                        // face behind its own trim, a slab behind a facing):
                        // hidden there, it stops nothing first.
                        bool hidden = false;
                        index.each_hit(s + f.n * 0.005f, s + f.n * (u - 0.005f), [&](uint32_t, float) { hidden = true; });
                        if (hidden) return;
                    }
                    taken = true;
                    both_ways = both_ways || gone_reach[i].both_ways;
                });
                return taken;
            };
            // Whether s is in a doorway: a body's height or less over a floor
            // (just either side of f), and no collision stood within
            // drawn_fit_wall_band of it either way along f.n.
            const auto in_doorway = [&](Vec3 s) {
                if (floor_faces.empty()) return false;
                bool stood = false;
                const float band = float(drawn_fit_wall_band);
                before_index.each_hit(s - f.n * band, s + f.n * band, [&](uint32_t, float) { stood = true; });
                if (stood) return false;
                bool over = false;
                for (const float side : {0.0f, 0.3f, -0.3f}) {
                    const Vec3 at = s + Vec3{f.n.x, 0, f.n.z} * side;
                    floor_index.each_hit(at + Vec3{0, 0.1f, 0}, at - Vec3{0, doorway, 0}, [&](uint32_t, float) { over = true; });
                    if (over) break;
                }
                return over;
            };
            // A part of f: none of it if no sample faces a gone piece; whole if
            // none is in a doorway (as one with no gone piece facing it, over a
            // floor); else in quarters while over half a metre, at the least
            // put in if under half its samples are in the doorway.
            const auto take = [&](const auto& self, const std::array<Vec3, 3>& t, bool whole_f) -> void {
                const float longest = std::max({length(t[1] - t[0]), length(t[2] - t[1]), length(t[0] - t[2])});
                const int n = std::clamp(int(std::ceil(longest / 0.5f)), 1, 200);
                int hits = 0, open = 0, all = 0;
                const auto count = [&](Vec3 s) {
                    ++all;
                    if (probe(s)) {
                        ++hits;
                    } else if (in_doorway(s)) {
                        ++open;
                    }
                };
                for (const Vec3& s : samples(t)) count(s);
                for (int u = 1; u < n; ++u) {
                    for (int v = 1; u + v < n; ++v) {
                        count(t[0] + (t[1] - t[0]) * (float(u) / float(n)) + (t[2] - t[0]) * (float(v) / float(n)));
                    }
                }
                if (hits == 0 && (whole_f || open > 0)) return;
                if (open > 0 && longest > 0.5f) {
                    if (whole_f) ++fit.doorways;
                    const Vec3 ab = (t[0] + t[1]) * 0.5f, bc = (t[1] + t[2]) * 0.5f, ca = (t[2] + t[0]) * 0.5f;
                    for (const std::array<Vec3, 3>& q : {std::array<Vec3, 3>{t[0], ab, ca}, std::array<Vec3, 3>{ab, t[1], bc},
                                                         std::array<Vec3, 3>{ca, bc, t[2]}, std::array<Vec3, 3>{ab, bc, ca}}) {
                        self(self, q, false);
                    }
                    return;
                }
                if (open * 2 >= all) return;
                FacedTriangle part = f;
                part.t = t;
                added.push_back(part);
                added_both_ways.push_back(both_ways);
            };
            take(take, f.t, true);
        }
    }

    // An edge's piece left standing within a body's width of drawn walls
    // that now collide, all over (where a building's corner turns away from
    // its yard's corner), and not on what's drawn itself: no one fits between
    // the two, so it goes too.
    if (!added.empty()) {
        const TriangleIndex added_index(added);
        for (Edge& e : edges) {
            for (int c = 0; c < e.columns; ++c) {
                for (int r = 0; r < e.rows; ++r) {
                    uint8_t& went = e.gone[size_t(c * e.rows + r)];
                    if (went) continue;
                    std::array<Vec3, 3> lower, upper;
                    Vec3 at[5];
                    edge_piece(e, c, r, lower, upper, at);
                    bool close = true, on = false;
                    for (int k = 0; k < 5 && close; ++k) {
                        close = added_index.near(at[k], wall_band);
                        for (const float s : {1.0f, -1.0f}) {
                            const std::optional<float> u = drawn_along(at[k], e.m * s, tolerance, tolerance, e.m * -s);
                            on = on || (u && std::abs(*u) <= tolerance);
                        }
                    }
                    if (close && !on) {
                        went = 1;
                        ++fit.wall_pieces;
                    }
                }
            }
        }
    }

    // What's left of the walls: an edge whole if none of it went, else its
    // columns' runs of pieces left (neighbouring columns left alike as one).
    if (fit.wall_pieces > 0) {  // (else as they were, in their order)
        std::vector<std::array<Vec3, 3>> kept = std::move(other_walls);
        const auto panel = [&](const Edge& e, int c0, int c1, float f0, float f1) {
            const Vec3 cp = e.p + e.along * (float(c0) / float(e.columns)), cq = e.p + e.along * (float(c1) / float(e.columns));
            const Vec3 a = cp + e.up * f0, b = cq + e.up * f0, d = cq + e.up * f1, g = cp + e.up * f1;
            kept.push_back({a, b, d});
            kept.push_back({a, d, g});
            kept.push_back({a, d, b});
            kept.push_back({a, g, d});
        };
        for (const Edge& e : edges) {
            if (std::find(e.gone.begin(), e.gone.end(), uint8_t(1)) == e.gone.end()) {
                for (size_t k = 0; k < 4; ++k) kept.push_back(walls[e.first + k]);
                continue;
            }
            const auto column = [&](int c) {
                return std::vector<uint8_t>(e.gone.begin() + c * e.rows, e.gone.begin() + (c + 1) * e.rows);
            };
            for (int c = 0; c < e.columns;) {
                const std::vector<uint8_t> left = column(c);
                int to = c + 1;
                while (to < e.columns && column(to) == left) ++to;
                int run_from = -1;
                for (int r = 0; r <= e.rows; ++r) {
                    const bool standing = r < e.rows && !left[size_t(r)];
                    if (standing && run_from < 0) run_from = r;
                    if (!standing && run_from >= 0) {
                        panel(e, c, to, float(run_from) / float(e.rows), float(r) / float(e.rows));
                        run_from = -1;
                    }
                }
                c = to;
            }
        }
        walls = std::move(kept);
    }

    // Behind the drawn walls put in their pieces' place, a panel for
    // bodies only: a body coming through the drawn wall from behind (where a
    // building's walls are its rooms' only stop, no outside floor's edge
    // walls round it) still stops. Shots stop at what's drawn. (A drawn
    // face's turned copy would do as much at many times the triangles.)
    // With its floor's side known, the panel faces away from the floor, at
    // the piece where the drawn wall stood in front of it, else just behind
    // the drawn wall (where the piece stood out in front of it): never
    // between the room and what's drawn, which core::World would read as
    // the room being inside something (World::inside_solid: its nav grid
    // leaves such a room out). Not known, the piece faces the drawn wall
    // where it stood.
    if (backs != nullptr) {
        for (const Edge& e : edges) {
            // A piece's panel: its side (0: none) and how far along m from
            // the piece it stands, the way it faces (+1 along m, -1 against).
            struct Panel {
                int8_t side = 0;
                float off = 0;
                int8_t faces = 0;
                bool operator==(const Panel& o) const {
                    return side == o.side && faces == o.faces && std::abs(off - o.off) < 0.05f;
                }
            };
            const auto panel_of = [&](int c, int r) {
                const size_t i = size_t(c * e.rows + r);
                Panel p;
                p.side = e.back[i];
                if (p.side == 0) return p;
                if (e.room == 0) {
                    p.faces = p.side;
                } else if (p.side == e.room) {
                    p.faces = int8_t(-e.room);  // the drawn wall in front of it: where it stood
                } else {
                    p.faces = int8_t(-e.room);  // it stood in front: just behind the drawn wall
                    p.off = float(p.side) * (e.depth[i] + 0.02f);
                }
                return p;
            };
            const auto column = [&](int c) {
                std::vector<Panel> out;
                for (int r = 0; r < e.rows; ++r) out.push_back(panel_of(c, r));
                return out;
            };
            for (int c = 0; c < e.columns;) {
                const std::vector<Panel> panels = column(c);
                int to = c + 1;
                while (to < e.columns && column(to) == panels) ++to;
                for (int r = 0; r < e.rows;) {
                    int r1 = r + 1;
                    while (r1 < e.rows && panels[size_t(r1)] == panels[size_t(r)]) ++r1;
                    const Panel& p = panels[size_t(r)];
                    if (p.side != 0) {
                        // The farthest off of those merged into it.
                        float off = 0;
                        for (int cc = c; cc < to; ++cc) {
                            for (int rr = r; rr < r1; ++rr) {
                                const float o = panel_of(cc, rr).off;
                                if (std::abs(o) > std::abs(off)) off = o;
                            }
                        }
                        const Vec3 shift = e.m * off;
                        const Vec3 cp = e.p + e.along * (float(c) / float(e.columns)) + shift;
                        const Vec3 cq = e.p + e.along * (float(to) / float(e.columns)) + shift;
                        const float f0 = float(r) / float(e.rows), f1 = float(r1) / float(e.rows);
                        const Vec3 a = cp + e.up * f0, b = cq + e.up * f0, d = cq + e.up * f1, g = cp + e.up * f1;
                        // (a, b, d) faces against m.
                        if (p.faces > 0) {
                            backs->push_back({a, d, b});
                            backs->push_back({a, g, d});
                        } else {
                            backs->push_back({a, b, d});
                            backs->push_back({a, d, g});
                        }
                    }
                    r = r1;
                }
                c = to;
            }
        }
    }

    // What's drawn put in, in fewer triangles (within drawn_fit_simplify).
    std::vector<FacedTriangle> one_way, both_ways;
    for (size_t k = 0; k < added.size(); ++k) (added_both_ways[k] && backs == nullptr ? both_ways : one_way).push_back(added[k]);
    for (const auto* group : {&one_way, &both_ways}) {
        for (const FacedTriangle& f : simplified(*group, float(drawn_fit_simplify))) {
            for (const auto& t : part_under(f.t, float(under))) {
                if (length(cross(t[1] - t[0], t[2] - t[0])) < 1e-6f) continue;
                solids.push_back(t);
                if (group == &both_ways) solids.push_back({t[0], t[2], t[1]});
                ++fit.drawn;
            }
        }
    }
    return fit;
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
    for (const auto& [template_name, layout] : city.portal_layouts) templates.set_portal_layout(template_name, layout);
    const bool doorway_doors = !city.portal_layouts.empty();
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
    // And the floors carried over caves' drawn rock (Model::carried), with theirs.
    std::vector<std::vector<std::array<Vec3, 3>>> carried(areas.size());
    std::vector<std::vector<int>> carried_of(areas.size());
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
            DrawnFit fits;  // its collision put on what's drawn (fit_to_drawn)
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
                    // Every cell's floor (patched or Galaxies'), and the whole
                    // building's floors and collision as they were: a doorway
                    // fit_to_drawn keeps clear may run from one cell's floor
                    // under another's drawn arch.
                    std::vector<std::optional<FloorMesh>> cell_floors(layout.cells.size());
                    std::vector<std::array<Vec3, 3>> building_floors, building_standing;
                    for (size_t c = 0; c < layout.cells.size(); ++c) {
                        const PortalLayout::Cell& cell_layout = layout.cells[c];
                        if (c == 0) {
                            model.collision = collisions.load(cell_layout.appearance);  // the outside
                            model.collision.floors.clear();  // its own floors come with the cells below
                            model.collision.walls.clear();
                            building_standing = model.collision.solids;
                        }
                        if (c == 0 && patch && patch->has_outside) {
                            cell_floors[c] = patch->outside_floor;
                        } else if (patch && patch->floors.contains(c)) {
                            cell_floors[c] = patch->floors.at(c);
                        } else if (!cell_layout.floor.empty()) {
                            cell_floors[c] = parse_floor(library.read(cell_layout.floor));
                            // A cave's room's floor carried over its rock
                            // where it goes on gently and level (admin
                            // report 379), as export_building's.
                            if (c > 0) {
                                extend_cave_floor(*cell_floors[c], load_static_appearance(library, cell_layout.appearance),
                                                  layout, c, source);
                            }
                        }
                    }
                    const auto add_whole = [&](const FloorMesh& floor) {
                        AppearanceCollision whole;
                        add_floor_collision(floor, Mat4{}, whole);
                        building_floors.insert(building_floors.end(), whole.floors.begin(), whole.floors.end());
                        building_standing.insert(building_standing.end(), whole.walls.begin(), whole.walls.end());
                    };
                    for (const std::optional<FloorMesh>& floor : cell_floors) {
                        if (floor) add_whole(*floor);
                    }
                    if (patch) {
                        for (const BuildingPatch::Cell& cell : patch->cells) add_whole(cell.floor);
                    }
                    for (size_t c = 0; c < layout.cells.size(); ++c) {
                        const PortalLayout::Cell& cell_layout = layout.cells[c];
                        const std::optional<FloorMesh>& patched_floor = cell_floors[c];
                        const StaticMesh drawn = c == 0 && patch && patch->has_outside
                                                     ? patch->outside
                                                     : load_static_appearance(library, cell_layout.appearance);
                        if (patched_floor) {
                            const FloorMesh& floor = *patched_floor;
                            // Its floor's edge walls (and the outside's own
                            // collision) put on its walls as drawn where they
                            // stand off them (bug report 214); the outside's
                            // drawn walls only under shell_least, where its
                            // shell (building_shell) starts.
                            AppearanceCollision cell_collision;
                            add_floor_collision(floor, Mat4{}, cell_collision);
                            std::vector<std::array<Vec3, 3>> fitted;
                            const DrawnFit fit = fit_to_drawn(c == 0 ? model.collision.solids : fitted,
                                                              cell_collision.walls, drawn,
                                                              c == 0 ? shell_least : 1e30, &model.backs,
                                                              &building_floors, &building_standing);
                            fits.solid_pieces += fit.solid_pieces;
                            fits.wall_pieces += fit.wall_pieces;
                            fits.drawn += fit.drawn;
                            fits.doorways += fit.doorways;
                            model.collision.solids.insert(model.collision.solids.end(), fitted.begin(), fitted.end());
                            model.collision.floors.insert(model.collision.floors.end(), cell_collision.floors.begin(),
                                                          cell_collision.floors.end());
                            model.collision.walls.insert(model.collision.walls.end(), cell_collision.walls.begin(),
                                                         cell_collision.walls.end());
                            if (c == 0) {
                                AppearanceCollision outside;
                                add_floor_collision(floor, Mat4{}, outside);
                                model.outside = std::move(outside.floors);
                                model.outside_floors = model.collision.floors.size();
                            }
                            if (c > 0) {
                                AppearanceCollision room;
                                add_floor_collision(floor, Mat4{}, room);
                                // Galaxies' floor only, not what's carried over the
                                // drawn rock (extend_cave_floor), which is the drawn
                                // rooms' already: kept here, it kept the terrain
                                // over the rock's foot (its ceiling low over it), and
                                // from the hillside behind the Darklighter cave a way
                                // ran in over that terrain inside the rock and down
                                // the carried rock to the first tunnel (galaxy_test).
                                if (floor.drawn_from < room.floors.size()) {
                                    model.carried.insert(model.carried.end(),
                                                         room.floors.begin() + ptrdiff_t(floor.drawn_from),
                                                         room.floors.end());
                                    room.floors.resize(floor.drawn_from);
                                }
                                model.rooms.insert(model.rooms.end(), room.floors.begin(), room.floors.end());
                                // (Named for it, as "elevator", or within
                                // a name, as the Emperor's Retreat's
                                // "empelevator" up to his throne room.)
                                if (cell_layout.name.find("elevator") != std::string::npos) {
                                    model.lifts.push_back(room.floors);
                                }
                            }
                        }
                        if (c == 0 && !patched_floor) {  // (its outside's collision, no floor)
                            std::vector<std::array<Vec3, 3>> no_walls;
                            const DrawnFit fit = fit_to_drawn(model.collision.solids, no_walls, drawn, shell_least);
                            fits.solid_pieces += fit.solid_pieces;
                            fits.drawn += fit.drawn;
                            fits.doorways += fit.doorways;
                        }
                        add_drawn_floors(drawn, c > 0 ? model.drawn_rooms : model.drawn_outside);
                        if (c == 0) {
                            model.shell = building_shell(drawn);
                            model.outside_solids = model.collision.solids.size();
                            for (const PortalLayout::CellPortal& link : cell_layout.portals) {
                                if (!link.passable || link.portal < 0 || size_t(link.portal) >= layout.portals.size() ||
                                    layout.portals[size_t(link.portal)].size() < 3) {
                                    continue;
                                }
                                std::vector<Vec3>& way = model.ways_in.emplace_back();
                                for (const Vec3& v : layout.portals[size_t(link.portal)]) way.push_back(to_gltf(v));
                            }
                        }
                        if (c > 0) {
                            model.room_shapes.push_back(room_shape(drawn));
                            model.room_of.resize(model.rooms.size(), int(model.room_shapes.size()) - 1);
                            model.drawn_room_of.resize(model.drawn_rooms.size(), int(model.room_shapes.size()) - 1);
                            model.carried_of.resize(model.carried.size(), int(model.room_shapes.size()) - 1);
                        }
                        // A doorway's door, named on either side: once.
                        // Without a hardpoint (the player corvette's), where its
                        // doorway puts it (doorway_door_transform), in a structure
                        // drawn with a layout of its own only (city ships): towns'
                        // and houses' such doors stay left out, as they were.
                        for (const PortalLayout::CellPortal& link : cell_layout.portals) {
                            if (doorway_doors && !link.door_style.empty() && !link.has_door_hardpoint && link.portal >= 0 &&
                                size_t(link.portal) < layout.portals.size() &&
                                layout.portals[size_t(link.portal)].size() >= 3) {
                                if (doorways.insert(link.portal).second) {
                                    model.doors.push_back({link.door_style, int(c),
                                                           doorway_door_transform(layout.portals[size_t(link.portal)])});
                                }
                            } else if (!link.door_style.empty() && link.has_door_hardpoint &&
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
                            AppearanceCollision cell_collision;
                            add_floor_collision(cell.floor, Mat4{}, cell_collision);
                            std::vector<std::array<Vec3, 3>> fitted;
                            const DrawnFit fit =
                                fit_to_drawn(fitted, cell_collision.walls, cell.mesh, 1e30, &model.backs, &building_floors,
                                             &building_standing);
                            fits.solid_pieces += fit.solid_pieces;
                            fits.wall_pieces += fit.wall_pieces;
                            fits.drawn += fit.drawn;
                            fits.doorways += fit.doorways;
                            model.collision.solids.insert(model.collision.solids.end(), fitted.begin(), fitted.end());
                            model.collision.floors.insert(model.collision.floors.end(), cell_collision.floors.begin(),
                                                          cell_collision.floors.end());
                            model.collision.walls.insert(model.collision.walls.end(), cell_collision.walls.begin(),
                                                         cell_collision.walls.end());
                            AppearanceCollision room;
                            add_floor_collision(cell.floor, Mat4{}, room);
                            model.rooms.insert(model.rooms.end(), room.floors.begin(), room.floors.end());
                            add_drawn_floors(cell.mesh, model.drawn_rooms);
                            model.room_shapes.push_back(room_shape(cell.mesh));
                            model.room_of.resize(model.rooms.size(), int(model.room_shapes.size()) - 1);
                            model.drawn_room_of.resize(model.drawn_rooms.size(), int(model.room_shapes.size()) - 1);
                            model.carried_of.resize(model.carried.size(), int(model.room_shapes.size()) - 1);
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
                    const bool extent = !model.collision.solids.empty();  // (not just fit_to_drawn's)
                    if (!model.collision.walls.empty() || !model.collision.solids.empty()) {
                        const StaticMesh drawn_mesh = load_static_appearance(library, source);
                        const DrawnPoints drawn(drawn_mesh);
                        if (const size_t lowered = clip_walls_to_drawn(model.collision.walls, drawn)) {
                            log << std::format("  {}: {} floor-edge walls cut to what's drawn\n", source, lowered);
                        }
                        if (const size_t cut = clip_solids_to_drawn(model.collision.solids, drawn)) {
                            log << std::format("  {}: {} solid pieces cut to what's drawn\n", source, cut);
                        }
                        // Then put on what's drawn where it stands off it
                        // (bug report 214): its floor-edge walls always, its
                        // solids if it's drawn big enough (not furniture's
                        // and crates' boxes).
                        Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
                        for (const StaticMesh::Part& part : drawn_mesh.parts) {
                            for (const Vec3& raw : part.positions) {
                                const Vec3 v = to_gltf(raw);
                                lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
                                hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
                            }
                        }
                        const bool big = std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z}) >= float(drawn_fit_least_size);
                        std::vector<std::array<Vec3, 3>> fitted;
                        fits = fit_to_drawn(big ? model.collision.solids : fitted, model.collision.walls, drawn_mesh, 1e30,
                                            &model.backs, &model.collision.floors);
                        model.collision.solids.insert(model.collision.solids.end(), fitted.begin(), fitted.end());
                        const double undrawn = undrawn_area(model.collision.solids, drawn);
                        if (undrawn > 0.5) {
                            log << std::format("  UNDRAWN {}: {:.1f} m2 of its solids drawn nowhere\n", source, undrawn);
                        }
                    }
                    // A model stands outside: its floors are outside floors
                    // (a filler building's yard reached 20 m into a house).
                    model.outside_floors = model.collision.floors.size();
                    // What holds them up over the terrain (admin report 287):
                    // none, so its floors stay as placed, if nothing it draws
                    // lies where any of them is (a floor Galaxies hid on
                    // purpose: poi_tato_sarlacc_collision's 933 m2 rim, its
                    // one drawn quad 32 m under it at the pit's bottom).
                    if (!model.collision.floors.empty()) {
                        model.drawn_floors = model_drawn_floors(load_static_appearance(library, source));
                        if (!draws_any_floor(model.drawn_floors, model.collision.floors)) {
                            model.drawn_floors.clear();
                        }
                    }
                    if (!extent || model.collision.solids.empty()) {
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
                if (fits.drawn > 0) {
                    log << std::format("  {}: {} solid and {} wall pieces off what's drawn, {} drawn triangles in their "
                                       "place, {} behind them for bodies, {} cut round doorways\n",
                                       source, fits.solid_pieces, fits.wall_pieces, fits.drawn, model.backs.size(),
                                       fits.doorways);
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
    // the terrain go too (outside_floor_grounded, bug report 180). And a
    // model's placed outdoors, held up by its own drawn floors and the
    // buildings' (models_drawn: a filler building's yard floated 2.4 m over
    // Wayfar's sand, admin report 287). A model's in a building's rooms
    // stays as it is, and so does one that draws nothing where its floors
    // are (draws_any_floor): a floor Galaxies placed unseen on purpose (the
    // Sarlacc pit's rim, poi_tato_sarlacc_collision, 21 m over the pit's floor).
    enum Grounded : uint8_t { not_grounded, building_floor, model_floor };
    std::vector<Grounded> outside_floor_grounds;
    std::vector<std::array<Vec3, 3>> models_drawn;  // placed, game space
    // Whose each model floor is (an index into model_floor_owners), and how
    // much of each owner's floors went (m2 seen from above): logged.
    struct FloorOwner {
        std::string template_name;
        Vec3 position;  // Galaxies
        double area = 0, gone = 0;
    };
    std::vector<FloorOwner> model_floor_owners;
    std::vector<size_t> outside_floor_owner;
    size_t floating_outside = 0, floating_models = 0;  // (the latter of the former: models')
    // Buildings' outsides as drawn (bug report 175), placed: kept back as
    // outside floors are, then each piece standing in a room's air left out.
    // Those wholly buried (every corner deeper under the terrain than
    // outside_floor_depth: a cave's rock inside its hill) are left out at once.
    size_t shell_buried = 0, shell_in_rooms = 0;
    std::vector<std::array<Vec3, 3>> shell_roofs, shell_walls;
    // Buildings' outside's extents (Model::outside_solids), placed: what
    // faces up or down at 45 degrees or more is a roof, the rest walls, left
    // out where they stand in a room as the shell's are.
    constexpr double extent_roof_least = 0.7071;
    size_t extent_in_rooms = 0;
    std::vector<std::array<Vec3, 3>> extent_roofs, extent_walls;
    // And buildings' ways in from outside (Model::ways_in), placed: their
    // extents' walls are left out in them (extent_in_doorways).
    std::vector<std::vector<Vec3>> ways_in;
    size_t extent_in_doorways = 0;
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
        for (const std::vector<Vec3>& way : model.ways_in) {
            std::vector<Vec3>& at = ways_in.emplace_back();
            for (const Vec3& v : way) at.push_back(p.apply(v));
        }
        static const std::vector<std::array<Vec3, 3>> none;
        for (const auto* list : {&model.collision.solids, &model.collision.floors, &model.collision.walls,
                                 inside < 0 ? &model.stand_in : &none}) {
            for (size_t i = 0; i < list->size(); ++i) {
                const std::array<Vec3, 3> t{p.apply((*list)[i][0]), p.apply((*list)[i][1]), p.apply((*list)[i][2])};
                if (list == &model.collision.floors && i < model.outside_floors) {
                    if (buried_wall(t)) {
                        ++buried_outside;
                    } else {
                        if (!building && inside < 0 && !model.drawn_floors.empty() &&
                            (model_floor_owners.empty() ||
                             model_floor_owners.back().template_name != node.template_name ||
                             model_floor_owners.back().position.x != node.position.x ||
                             model_floor_owners.back().position.z != node.position.z)) {
                            model_floor_owners.push_back({node.template_name, node.position});
                        }
                        outside_floor_owner.push_back(model_floor_owners.empty() ? 0 : model_floor_owners.size() - 1);
                        outside_floors.push_back(t);
                        outside_floor_grounds.push_back(building                                    ? building_floor
                                                        : inside < 0 && !model.drawn_floors.empty() ? model_floor
                                                                                                    : not_grounded);
                    }
                    continue;
                }
                // A building's outside's extent stops nobody in its rooms
                // either: where it stands in one (the Rancher's house's on
                // Tatooine: two boxes whose shared side shut its foyer's
                // doorway, and a lid over its stairs down), it goes, as its
                // drawn outside's roofs and walls do (shell_roofs, shell_walls).
                if (building && list == &model.collision.solids && i < model.outside_solids) {
                    const Vec3 n = cross(t[1] - t[0], t[2] - t[0]);
                    const double nl = length(n);
                    if (nl > 1e-9 && std::abs(n.y) / nl >= extent_roof_least) {
                        extent_roofs.push_back(t);
                    } else {
                        extent_walls.push_back(t);
                    }
                    continue;
                }
                collision.triangles.push_back({to_core(t[0]), to_core(t[1]), to_core(t[2])});
            }
        }
        for (const auto& b : model.backs) {  // (bodies only)
            const std::array<Vec3, 3> t{p.apply(b[0]), p.apply(b[1]), p.apply(b[2])};
            collision.triangles.push_back({to_core(t[0]), to_core(t[1]), to_core(t[2]),
                                           uint8_t(core::blocks_characters | core::blocks_vehicles)});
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
        for (size_t i = 0; i < model.carried.size(); ++i) {
            const auto& t = model.carried[i];
            carried[area].push_back({p.apply(t[0]), p.apply(t[1]), p.apply(t[2])});
            carried_of[area].push_back(first_room + model.carried_of[i]);
        }
        for (const auto& t : model.outside) {
            outsides[area].push_back({p.apply(t[0]), p.apply(t[1]), p.apply(t[2])});
        }
        for (const auto& t : model.drawn_outside) {
            drawn_outsides[area].push_back({p.apply(t[0]), p.apply(t[1]), p.apply(t[2])});
        }
        if (inside < 0) {
            for (const auto& t : model.drawn_floors) {
                models_drawn.push_back({p.apply(t[0]), p.apply(t[1]), p.apply(t[2])});
            }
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

    // What the snapshot's objects make of the ground (the terrain and their
    // collision): where a hub's placement with no Height stands
    // (core::placed_floor), worked out at the first, after every snapshot
    // object (the hub's come last), so none stands on another of the hub's.
    std::optional<core::Heightfield> floor_ground;
    std::optional<core::World> floor_world;
    for (const SnapshotNode& listed : nodes) {
        SnapshotNode node = listed;
        const bool recruiter = node.parent_id == -1;
        // The snapshot's own (0), and a hub's: war terminals (-1), service
        // terminals (-2) and [place]s (-3).
        if (node.parent_id != 0 && node.parent_id != -1 && node.parent_id != -2 && node.parent_id != -3) {
            continue;
        }
        if (std::isnan(node.position.y)) {
            if (!floor_world) {
                floor_ground.emplace(core::load_bake(city.bake));
                floor_world.emplace(*floor_ground);
                floor_world->add_map_collision(collision);
            }
            const double terrain = floor_ground->height_at(-node.position.x, node.position.z);
            node.position.y = float(core::placed_floor(*floor_world, -node.position.x, node.position.z).y);
            if (std::abs(node.position.y - terrain) > 0.05) {
                log << std::format("  {} at {} {}: no Height, on a floor at {:.2f} ({:.2f} m over the terrain)\n",
                                   node.template_name, node.position.x, node.position.z, node.position.y,
                                   node.position.y - terrain);
            }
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
        for (const auto& t : models_drawn) all_drawn.push_back(&t);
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
            std::any_of(outside_floor_grounds.begin(), outside_floor_grounds.end(),
                        [](Grounded g) { return g != not_grounded; })) {
            placed_ground = core::load_bake(city.bake);
        }
        const auto terrain_height = [&](double x, double z) { return placed_ground->height_at(x, z); };
        for (size_t f = 0; f < outside_floors.size(); ++f) {
            const auto& t = outside_floors[f];
            gather(t);
            const std::vector<std::array<Vec3, 3>> left = outside_floor_left(t, near, &over_rooms);
            if (city.use_nodes || outside_floor_grounds[f] == not_grounded) {
                for (const auto& piece : left) {
                    collision.triangles.push_back({to_core(piece[0]), to_core(piece[1]), to_core(piece[2])});
                }
                continue;
            }
            gather_drawn(t);
            const size_t before = floating_outside;
            const auto seen_area = [](const std::array<Vec3, 3>& q) {
                return std::abs(double(q[1].x - q[0].x) * (q[2].z - q[0].z) - double(q[2].x - q[0].x) * (q[1].z - q[0].z)) / 2;
            };
            double area = 0, stays = 0;
            for (const auto& kept : left) {
                area += seen_area(kept);
                for (const auto& piece : outside_floor_grounded(kept, near_drawn, terrain_height, &floating_outside)) {
                    stays += seen_area(piece);
                    collision.triangles.push_back({to_core(piece[0]), to_core(piece[1]), to_core(piece[2])});
                }
            }
            if (outside_floor_grounds[f] == model_floor) {
                floating_models += floating_outside - before;
                FloorOwner& owner = model_floor_owners[outside_floor_owner[f]];
                owner.area += area;
                owner.gone += area - stays;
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
        for (const auto& t : extent_roofs) {
            gather(t);
            // (Even level with a room's floor or under it: the room's own
            // floor is walked on there, and a piece left 0.3 m over the
            // Rancher's house's back bedroom's floor shut its doorway.)
            for (const auto& piece : outside_floor_left(t, near, &extent_in_rooms, -0.5)) {
                collision.triangles.push_back({to_core(piece[0]), to_core(piece[1]), to_core(piece[2])});
            }
        }
        const DoorwayIndex doorways(ways_in);
        for (const auto& t : extent_walls) {
            gather(t);
            for (const auto& left : shell_wall_left(t, near, &extent_in_rooms)) {
                for (const auto& piece : doorways.left_out_of(left, &extent_in_doorways)) {
                    collision.triangles.push_back({to_core(piece[0]), to_core(piece[1]), to_core(piece[2])});
                }
            }
        }
    }

    const std::filesystem::path objects_path = city.bake.string() + ".objects.json";
    std::ofstream(objects_path, std::ios::binary) << objects.str();
    core::save_lifts(lifts, core::lifts_path(city.bake));
    std::vector<core::TerrainHoles> patches;
    std::string holes_text;
    std::optional<core::Heightfield> ground;
    size_t ceilings = 0, roofs = 0;
    for (size_t i = 0; i < areas.size(); ++i) {
        if (city.use_nodes || (rooms[i].empty() && drawn_rooms[i].empty() && carried[i].empty())) {
            continue;
        }
        if (!ground) {
            ground = core::load_bake(city.bake);
        }
        patches.push_back(room_terrain_holes(
            rooms[i], drawn_rooms[i], [&](double x, double z) { return ground->height_at(x, z); },
            site_room_depth, outsides[i], drawn_outsides[i], room_shapes[i], room_of[i], drawn_room_of[i],
            areas[i].open_outside, carried[i], carried_of[i]));
        holes_text += std::format("; {} {} x {}", areas[i].name, patches.back().width, patches.back().height);
        // A room's ceiling under the ground, or where the terrain's taken
        // away or hidden over it: it stands for the rock, drawn only, and a
        // shot from the room went up through it and out of the terrain's
        // holes into the open (a player's report, 2026-12-28: "im getting shot
        // through the walls of the cave when i cant see enemys"; the Rebel
        // bunkers' entrance halls, the research facilities' upper rooms, from
        // a cell next door up through the rock and out where the hole is). It
        // stops shots (not bodies: its walked floors and walls do, and a lift
        // rides up through its shaft's), also where it stands over the terrain
        // in a hole (a room poking up out of a slope, as Naboo's Mauler
        // Stronghold's main hall does: a shot went out over the ground).
        // There, with nothing of the building over it (no room's, no drawn
        // outside's), it's the room's roof in the open and stops everything:
        // nobody walking over the hole drops in through it.
        const core::TerrainHoles& holes = patches.back();
        constexpr double cover_cell = 2.0;  // m
        constexpr double void_ground = -999;  // m (rebuild_imported_assets.py VOID_FLOOR: -1000)
        using CoverGrid = std::unordered_map<int64_t, std::vector<const std::array<Vec3, 3>*>>;
        CoverGrid covers, floors_grid;
        const auto cover_key = [](int64_t cx, int64_t cz) { return (cx << 32) ^ (cz & 0xffffffff); };
        const auto add_to = [&](CoverGrid& grid, const std::array<Vec3, 3>& t) {
            const auto lo_x = int64_t(std::floor(std::min({t[0].x, t[1].x, t[2].x}) / cover_cell));
            const auto hi_x = int64_t(std::floor(std::max({t[0].x, t[1].x, t[2].x}) / cover_cell));
            const auto lo_z = int64_t(std::floor(std::min({t[0].z, t[1].z, t[2].z}) / cover_cell));
            const auto hi_z = int64_t(std::floor(std::max({t[0].z, t[1].z, t[2].z}) / cover_cell));
            if ((hi_x - lo_x + 1) * (hi_z - lo_z + 1) > 4096) return;  // (none that big over a room's ceiling)
            for (int64_t cx = lo_x; cx <= hi_x; ++cx) {
                for (int64_t cz = lo_z; cz <= hi_z; ++cz) grid[cover_key(cx, cz)].push_back(&t);
            }
        };
        for (const RoomShape& shape : room_shapes[i]) {
            for (const auto& t : shape.roof) add_to(covers, t);
        }
        for (const auto& t : drawn_outsides[i]) add_to(covers, t);
        for (const auto& t : rooms[i]) add_to(covers, t), add_to(floors_grid, t);
        for (const auto& t : drawn_rooms[i]) add_to(covers, t), add_to(floors_grid, t);
        // The heights of what in `grid` lies over or under (x z).
        const auto heights_at = [&](const CoverGrid& grid, double x, double z, auto&& each) {
            const auto found = grid.find(cover_key(int64_t(std::floor(x / cover_cell)), int64_t(std::floor(z / cover_cell))));
            if (found == grid.end()) return;
            for (const std::array<Vec3, 3>* t : found->second) {
                const Vec3& a = (*t)[0];
                const Vec3& b = (*t)[1];
                const Vec3& c = (*t)[2];
                const double area = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
                if (std::abs(area) < 1e-9) continue;
                const double wb = ((x - a.x) * (c.z - a.z) - (c.x - a.x) * (z - a.z)) / area;
                const double wc = ((b.x - a.x) * (z - a.z) - (x - a.x) * (b.z - a.z)) / area;
                if (wb < 0 || wc < 0 || wb + wc > 1) continue;
                if (each(a.y + wb * (b.y - a.y) + wc * (c.y - a.y))) return;
            }
        };
        // Something of the building over (x y z): a room's roof or floor
        // (a deck's floor just over the ceiling of the room under it, as
        // the corvettes' are), its drawn outside.
        const auto covered = [&](double x, double y, double z) {
            bool over = false;
            heights_at(covers, x, z, [&](double h) { return over = h > y + 0.02; });
            return over;
        };
        // A room's floor under (x y z) within a body's height: the face is
        // no ceiling but a low one's (a rail's coping, a ledge's underside,
        // as round Exar Kun's temple's great hall, 1.3 m up), which nobody
        // stands under and walks round: left out, as a bot's way checks
        // under it with a shot.
        constexpr double ceiling_least = 2.0;  // m over a floor
        const auto low = [&](double x, double y, double z) {
            bool under = false;
            heights_at(floors_grid, x, z, [&](double h) { return under = h < y - 0.05 && h > y - ceiling_least; });
            return under;
        };
        for (const RoomShape& shape : room_shapes[i]) {
            for (const auto& t : shape.roof) {
                const double x = (t[0].x + t[1].x + t[2].x) / 3.0, y = (t[0].y + t[1].y + t[2].y) / 3.0,
                             z = (t[0].z + t[1].z + t[2].z) / 3.0;
                const double column = std::floor((x - holes.x0) / holes.cell), row = std::floor((z - holes.z0) / holes.cell);
                // (Facing down only: a ceiling's, not a floor's or a step's,
                // which its walked floors stand for. glTF space winds a face
                // seen from below with its cross product up here: a stair's
                // treads came out the other way.)
                if (cross(t[1] - t[0], t[2] - t[0]).y <= 0) continue;
                const bool holed = column >= 0 && row >= 0 && column < holes.width && row < holes.height &&
                                   holes.cells[size_t(row) * size_t(holes.width) + size_t(column)] != 0;
                // (No ground at all, a void's: an instance's ship in space,
                // the corvettes'. Nothing of the rock to stand for.)
                if (ground->height_at(x, z) <= void_ground) continue;
                const bool over_ground = ground->height_at(x, z) < y + 0.05;
                // (Over the terrain, nothing taken away under its middle, but
                // at a hole's edge: the terrain runs through the room over
                // heads and a shot went up under it and out of the hole, as
                // in Dathomir's warren's big room 58.)
                const auto near_hole = [&] {
                    constexpr double reach = 3.0;  // m
                    const auto at = [&](double v, double origin) { return int64_t(std::floor((v - origin) / holes.cell)); };
                    const int64_t c0 = std::max<int64_t>(0, at(std::min({t[0].x, t[1].x, t[2].x}) - reach, holes.x0));
                    const int64_t c1 = std::min<int64_t>(holes.width - 1, at(std::max({t[0].x, t[1].x, t[2].x}) + reach, holes.x0));
                    const int64_t r0 = std::max<int64_t>(0, at(std::min({t[0].z, t[1].z, t[2].z}) - reach, holes.z0));
                    const int64_t r1 = std::min<int64_t>(holes.height - 1, at(std::max({t[0].z, t[1].z, t[2].z}) + reach, holes.z0));
                    for (int64_t r = r0; r <= r1; ++r) {
                        for (int64_t c = c0; c <= c1; ++c) {
                            if (holes.cells[size_t(r) * size_t(holes.width) + size_t(c)] != 0) return true;
                        }
                    }
                    return false;
                };
                if (!holed && over_ground && !near_hole()) continue;
                if (low(x, y, z)) continue;
                // (A roof only where it's near level: a cave's overhanging
                // walls, down to its floors, stay shots-only, as they're no
                // roof and walls stand for them.)
                const Vec3 n = cross(t[1] - t[0], t[2] - t[0]);
                const bool level = n.y >= 0.7f * length(n);
                // (Not over a lid: it holds anyone over it already, and a
                // roof there, a cave's ceiling over the terrain, stood in the
                // open where nobody had met one before: behind the
                // Darklighter cave, where galaxy_test walks round it.)
                const bool lidded =
                    holed && holes.cells[size_t(row) * size_t(holes.width) + size_t(column)] == core::TerrainHoles::lid_cell;
                const bool roof = holed && !lidded && over_ground && level && !covered(x, y, z);
                collision.triangles.push_back(
                    {to_core(t[0]), to_core(t[1]), to_core(t[2]),
                     uint8_t(roof ? core::blocks_characters | core::blocks_shots | core::blocks_vehicles : core::blocks_shots)});
                ++ceilings;
                roofs += roof ? 1 : 0;
            }
        }
    }
    core::save_map_collision(collision, core::map_collision_path(city.bake));
    if (!patches.empty()) {
        core::save_terrain_hole_patches(patches, city.bake.string() + ".holes");
    }
    log << std::format("placed {} objects ({} inside buildings, {} doors, {} models, {} colliding as drawn) in {} "
                       "town(s) in {}; {} collision triangles (outside floor left out: {} buried, {} pieces over "
                       "rooms, {} pieces in the air, {} of them models'; buildings' outsides from {} m up: {} roof "
                       "and {} wall triangles, {} buried, {} pieces in rooms left out; their extents' {} roof and {} wall "
                       "triangles, {} pieces in rooms and {} in doorways left out; {} rooms' ceiling triangles under the ground or its holes, for "
                       "shots, {} of them roofs in the open); {} lifts; terrain holes over the rooms{}\n",
                       placed_count, furniture, doors, models.size(), stood_in, areas.size(), out_dir.string(),
                       collision.triangles.size(), buried_outside, over_rooms, floating_outside, floating_models,
                       shell_least,
                       shell_roofs.size(), shell_walls.size(), shell_buried, shell_in_rooms, extent_roofs.size(),
                       extent_walls.size(), extent_in_rooms, extent_in_doorways, ceilings, roofs, lifts.size(),
                       holes_text.empty() ? std::string(": none") : holes_text);
    for (const auto& [why, count] : skipped) {
        log << std::format("  not placed: {} ({})\n", why, count);
    }
    // Models' floors in the air (admin report 287), the most first.
    std::sort(model_floor_owners.begin(), model_floor_owners.end(),
              [](const FloorOwner& a, const FloorOwner& b) { return a.gone > b.gone; });
    for (const FloorOwner& owner : model_floor_owners) {
        if (owner.gone < 1) break;
        log << std::format("  floor in the air: {} at ({:.1f}, {:.1f}, {:.1f}): {:.0f} of {:.0f} m2 left out\n",
                           owner.template_name, owner.position.x, owner.position.y, owner.position.z, owner.gone,
                           owner.area);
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
                                                    const std::vector<std::array<Vec3, 3>>& rooms, size_t* dropped,
                                                    double under) {
    // under: m a room's floor lies under the outside floor to count...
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

std::vector<std::array<Vec3, 3>> model_drawn_floors(const StaticMesh& drawn) {
    std::vector<std::array<Vec3, 3>> out;
    for (const StaticMesh::Part& part : drawn.parts) {
        for (size_t i = 0; i + 2 < part.indices.size(); i += 3) {
            const std::array<Vec3, 3> t{to_gltf(part.positions[part.indices[i]]),
                                        to_gltf(part.positions[part.indices[i + 1]]),
                                        to_gltf(part.positions[part.indices[i + 2]])};
            const Vec3 n = cross(t[1] - t[0], t[2] - t[0]);
            const float l = length(n);
            if (l < 1e-8f || std::abs(n.y) < 0.7f * l) continue;  // upright, or a sliver
            out.push_back(t);
        }
    }
    return out;
}

bool draws_any_floor(const std::vector<std::array<Vec3, 3>>& drawn, const std::vector<std::array<Vec3, 3>>& floors) {
    constexpr double under = 1.0, over = 0.5;  // as outside_floor_grounded holds a floor up
    for (const auto& d : drawn) {
        const double dx0 = std::min({d[0].x, d[1].x, d[2].x}), dx1 = std::max({d[0].x, d[1].x, d[2].x});
        const double dz0 = std::min({d[0].z, d[1].z, d[2].z}), dz1 = std::max({d[0].z, d[1].z, d[2].z});
        const double dy0 = std::min({d[0].y, d[1].y, d[2].y}), dy1 = std::max({d[0].y, d[1].y, d[2].y});
        for (const auto& f : floors) {
            if (std::max({f[0].x, f[1].x, f[2].x}) >= dx0 && std::min({f[0].x, f[1].x, f[2].x}) <= dx1 &&
                std::max({f[0].z, f[1].z, f[2].z}) >= dz0 && std::min({f[0].z, f[1].z, f[2].z}) <= dz1 &&
                dy1 >= std::min({f[0].y, f[1].y, f[2].y}) - under && dy0 <= std::max({f[0].y, f[1].y, f[2].y}) + over) {
                return true;
            }
        }
    }
    return false;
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

namespace {
constexpr double doorway_reach = 0.6;  // m either side of a way in's plane
constexpr double doorway_cell = 8.0;   // m: DoorwayIndex's grid
constexpr double doorway_inset = 0.15; // m in from its sides: its jambs stay
int64_t doorway_key(int64_t cx, int64_t cz) { return (cx << 32) ^ (cz & 0xffffffff); }
}  // namespace

DoorwayIndex::DoorwayIndex(const std::vector<std::vector<Vec3>>& ways_in) {
    for (const std::vector<Vec3>& poly : ways_in) {
        if (poly.size() < 3) continue;
        const Vec3 n = cross(poly[1] - poly[0], poly[2] - poly[0]);
        const double across = std::hypot(double(n.x), double(n.z));
        if (across < 1e-6 || across < 0.5 * double(length(n))) continue;  // (a hatch in a floor)
        Way w;
        w.px = poly[0].x;
        w.pz = poly[0].z;
        w.nx = n.x / across;
        w.nz = n.z / across;
        w.u0 = w.y0 = w.lo_x = w.lo_z = 1e30;
        w.u1 = w.y1 = w.hi_x = w.hi_z = -1e30;
        for (const Vec3& v : poly) {
            const double u = (v.x - w.px) * -w.nz + (v.z - w.pz) * w.nx;
            w.u0 = std::min(w.u0, u);
            w.u1 = std::max(w.u1, u);
            w.y0 = std::min(w.y0, double(v.y));
            w.y1 = std::max(w.y1, double(v.y));
            w.lo_x = std::min(w.lo_x, double(v.x) - doorway_reach);
            w.hi_x = std::max(w.hi_x, double(v.x) + doorway_reach);
            w.lo_z = std::min(w.lo_z, double(v.z) - doorway_reach);
            w.hi_z = std::max(w.hi_z, double(v.z) + doorway_reach);
        }
        const uint32_t index = uint32_t(ways_.size());
        ways_.push_back(w);
        for (int64_t cx = int64_t(std::floor(w.lo_x / doorway_cell)); cx <= int64_t(std::floor(w.hi_x / doorway_cell)); ++cx) {
            for (int64_t cz = int64_t(std::floor(w.lo_z / doorway_cell)); cz <= int64_t(std::floor(w.hi_z / doorway_cell));
                 ++cz) {
                cells_[doorway_key(cx, cz)].push_back(index);
            }
        }
    }
}

std::vector<std::array<Vec3, 3>> DoorwayIndex::left_out_of(const std::array<Vec3, 3>& whole, size_t* dropped) const {
    const auto box_meets = [](const Way& w, const std::array<Vec3, 3>& t) {
        return w.hi_x >= std::min({t[0].x, t[1].x, t[2].x}) && w.lo_x <= std::max({t[0].x, t[1].x, t[2].x}) &&
               w.hi_z >= std::min({t[0].z, t[1].z, t[2].z}) && w.lo_z <= std::max({t[0].z, t[1].z, t[2].z}) &&
               w.y1 + 0.3 >= std::min({t[0].y, t[1].y, t[2].y}) && w.y0 - 0.3 <= std::max({t[0].y, t[1].y, t[2].y});
    };
    std::vector<uint32_t> near;
    {
        const double lo_x = std::min({whole[0].x, whole[1].x, whole[2].x});
        const double hi_x = std::max({whole[0].x, whole[1].x, whole[2].x});
        const double lo_z = std::min({whole[0].z, whole[1].z, whole[2].z});
        const double hi_z = std::max({whole[0].z, whole[1].z, whole[2].z});
        std::set<uint32_t> seen;
        for (int64_t cx = int64_t(std::floor(lo_x / doorway_cell)); cx <= int64_t(std::floor(hi_x / doorway_cell)); ++cx) {
            for (int64_t cz = int64_t(std::floor(lo_z / doorway_cell)); cz <= int64_t(std::floor(hi_z / doorway_cell)); ++cz) {
                const auto it = cells_.find(doorway_key(cx, cz));
                if (it == cells_.end()) continue;
                for (const uint32_t i : it->second) {
                    if (box_meets(ways_[i], whole) && seen.insert(i).second) near.push_back(i);
                }
            }
        }
    }
    std::vector<std::array<Vec3, 3>> kept;
    if (near.empty()) {
        kept.push_back(whole);
        return kept;
    }
    const auto in_way = [&](double x, double y, double z) {
        return std::any_of(near.begin(), near.end(), [&](uint32_t i) {
            const Way& w = ways_[i];
            const double d = (x - w.px) * w.nx + (z - w.pz) * w.nz;
            const double u = (x - w.px) * -w.nz + (z - w.pz) * w.nx;
            return std::abs(d) <= doorway_reach && u >= w.u0 + doorway_inset && u <= w.u1 - doorway_inset &&
                   y >= w.y0 - 0.3 && y <= w.y1 + 0.3;
        });
    };
    const auto flat = [](Vec3 a, Vec3 b) { return std::hypot(double(a.x - b.x), double(a.z - b.z)); };
    size_t left_out = 0;
    std::function<void(const std::array<Vec3, 3>&, int)> keep = [&](const std::array<Vec3, 3>& t, int depth) {
        if (std::none_of(near.begin(), near.end(), [&](uint32_t i) { return box_meets(ways_[i], t); })) {
            kept.push_back(t);
            return;
        }
        const double rise = std::max({t[0].y, t[1].y, t[2].y}) - std::min({t[0].y, t[1].y, t[2].y});
        if (depth < 16 && (std::max({flat(t[0], t[1]), flat(t[1], t[2]), flat(t[2], t[0])}) > 0.5 || rise > 1.0)) {
            const Vec3 ab = (t[0] + t[1]) * 0.5f, bc = (t[1] + t[2]) * 0.5f, ca = (t[2] + t[0]) * 0.5f;
            for (const std::array<Vec3, 3>& part : {std::array<Vec3, 3>{t[0], ab, ca}, std::array<Vec3, 3>{ab, t[1], bc},
                                                    std::array<Vec3, 3>{ca, bc, t[2]}, std::array<Vec3, 3>{ab, bc, ca}}) {
                keep(part, depth + 1);
            }
            return;
        }
        if (in_way((t[0].x + t[1].x + t[2].x) / 3.0, (t[0].y + t[1].y + t[2].y) / 3.0, (t[0].z + t[1].z + t[2].z) / 3.0)) {
            ++left_out;
            return;
        }
        kept.push_back(t);
    };
    keep(whole, 0);
    if (left_out == 0) {
        // (None in a way in: the triangle whole, not its pieces.)
        kept.assign(1, whole);
    } else if (dropped) {
        *dropped += left_out;
    }
    return kept;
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
                                      const std::vector<int>& drawn_room,
                                      bool open_outside,
                                      const std::vector<std::array<Vec3, 3>>& carried,
                                      const std::vector<int>& carried_room) {
    core::TerrainHoles holes;
    // Whether an outside floor's triangle is level enough to open the
    // terrain over (outside_floor_slope). The Darklighter cave's rock skirt
    // (54 degrees) lay 0.3 m under the hillside beside its ramp: the hole
    // over it, seen from below on the ramp, showed through the hill (bug
    // report 156).
    const double level_y = std::cos((open_outside ? 55.0 : outside_floor_slope) * std::numbers::pi / 180);
    // How deep under the terrain an outside floor has it taken away.
    const double outside_depth = open_outside ? 1e9 : outside_floor_depth;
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
                if (over > 0.02 && over < outside_depth) {
                    out.push_back(t);
                    break;
                }
            }
        }
        return out;
    };
    const std::vector<std::array<Vec3, 3>> outside_w = buried(outside_walked);
    const std::vector<std::array<Vec3, 3>> outside_d = buried(outside_drawn);
    if (walked.empty() && drawn.empty() && outside_w.empty() && outside_d.empty() && carried.empty()) {
        return holes;
    }
    double lo_x = 1e30, lo_z = 1e30, hi_x = -1e30, hi_z = -1e30;
    for (const auto* rooms : {&walked, &drawn, &outside_w, &outside_d, &carried}) {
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
    // A cave's floor carried over its drawn rock (extend_cave_floor, admin
    // report 379): the terrain standing up to 2.5 m over it, with a meter of
    // its room over the terrain there (under the room's ceiling and top), is
    // a lid (TerrainHoles::lid_cell) by a cell's center: there from above
    // only. Left whole, it stood 0.3 to 2.2 m over the floor along the
    // rock's foot, hidden over rock up to 45 degrees and drawn over steeper
    // rock: a false floor or a ceiling at head height (swbfo_hub_audit
    // --caves, TERRAIN IN ROOM). Taken away, it dropped anyone walking on it
    // from the open into the room under it: over the Darklighter cave's
    // first tunnel the ground runs in from beside the mouth over the top of
    // the wall at the floor's edge (galaxy_test). A lid holds them as the
    // ground did, and from the cave's floor under it it isn't there. Never
    // under the floor, nor where the terrain meets the room's ceiling (there
    // it closes the room). Nothing else of the carried floor counts here
    // (the roofs over holes, `low` ceilings).
    constexpr double carried_over = 2.5, carried_headroom = 1.0;
    for (size_t k = 0; k < carried.size(); ++k) {
        const auto& t = carried[k];
        if (k >= carried_room.size() || carried_room[k] < 0 || size_t(carried_room[k]) >= shapes.size()) {
            continue;
        }
        const RoomShape& room = shapes[size_t(carried_room[k])];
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
                const double ground = terrain_height(px, pz), floor = plane_height(t, px, pz);
                if (ground <= floor + 0.02 || ground > floor + carried_over) {
                    continue;
                }
                if (ground > room.top - carried_headroom ||
                    ground > room_ceiling_at(room, px, pz, floor) - carried_headroom) {
                    continue;
                }
                holes.lid(column, row);
            }
        }
    }
    // A building's drawn outside floor (a house's front step, a porch, a
    // walkway) the terrain stands just over: hidden by a cell's center only
    // (around them is the street, nothing to hide the terrain down to), and
    // only where it's shallow (a building set into a hillside keeps its
    // earth); taken away where it's walked on too. Beside the cloning centre
    // a house's step was 0.25 m under the street, which cut across it in the
    // rooms' holes' steps. Its walked floor alone cuts nothing: Galaxies'
    // outside floors reach past what's drawn (round the cloning centre's
    // front, under the street), and a hole there shows the sky through it.
    // A drawn ramp (sloped past outside_ramp_slope) keeps the terrain over
    // its buried foot: where a walked outside floor stands at the ground over
    // it (bug report 238: the Lucky Despot's gangway runs on 3 m past where
    // its walked floor meets the street, down to 1 m under it; the hole over
    // that showed a pit with the gangway's end in it).
    const double ramp_y = std::cos(outside_ramp_slope * std::numbers::pi / 180);
    const auto ramp = [&](const std::array<Vec3, 3>& t) {
        const double e1x = t[1].x - t[0].x, e1y = t[1].y - t[0].y, e1z = t[1].z - t[0].z;
        const double e2x = t[2].x - t[0].x, e2y = t[2].y - t[0].y, e2z = t[2].z - t[0].z;
        const double nx = e1y * e2z - e1z * e2y, ny = e1z * e2x - e1x * e2z, nz = e1x * e2y - e1y * e2x;
        const double length = std::sqrt(nx * nx + ny * ny + nz * nz);
        return length > 1e-12 && std::abs(ny) / length < ramp_y;
    };
    // Whether one of `walked` stands at the ground (ground_y) over a point
    // whose drawn floor is at drawn_y.
    const auto walked_at_ground = [&](const std::vector<const std::array<Vec3, 3>*>& walked, double px, double pz,
                                      double ground_y, double drawn_y) {
        for (const auto* w : walked) {
            const auto& u = *w;
            const double a = side(u[0].x, u[0].z, u[1].x, u[1].z, px, pz);
            const double b = side(u[1].x, u[1].z, u[2].x, u[2].z, px, pz);
            const double c = side(u[2].x, u[2].z, u[0].x, u[0].z, px, pz);
            if (!((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0))) {
                continue;
            }
            const double y = plane_height(u, px, pz);
            if (y >= ground_y - 0.02 && y <= ground_y + outside_floor_depth && y > drawn_y + 0.02) {
                return true;
            }
        }
        return false;
    };
    std::vector<bool> outside_drawn_at(holes.cells.size(), false);
    const auto mark_outside = [&](const std::vector<std::array<Vec3, 3>>& floors, bool walked_on) {
        for (const auto& t : floors) {
            const double x_lo = std::min({t[0].x, t[1].x, t[2].x}), x_hi = std::max({t[0].x, t[1].x, t[2].x});
            const double z_lo = std::min({t[0].z, t[1].z, t[2].z}), z_hi = std::max({t[0].z, t[1].z, t[2].z});
            // A drawn ramp's walked floors over it (all of them: outside_walked).
            std::vector<const std::array<Vec3, 3>*> walked_over;
            if (!walked_on && ramp(t)) {
                for (const auto& w : outside_walked) {
                    if (std::max({w[0].x, w[1].x, w[2].x}) >= x_lo && std::min({w[0].x, w[1].x, w[2].x}) <= x_hi &&
                        std::max({w[0].z, w[1].z, w[2].z}) >= z_lo && std::min({w[0].z, w[1].z, w[2].z}) <= z_hi) {
                        walked_over.push_back(&w);
                    }
                }
            }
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
                    const double ground_y = terrain_height(px, pz), drawn_y = plane_height(t, px, pz);
                    const double over = ground_y - drawn_y;
                    if (over <= 0.02 || over >= outside_depth) {
                        continue;
                    }
                    if (!walked_over.empty() && walked_at_ground(walked_over, px, pz, ground_y, drawn_y)) {
                        continue;  // a ramp's buried foot: the terrain stays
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
