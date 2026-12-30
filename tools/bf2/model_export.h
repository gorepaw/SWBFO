#pragma once

#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "bf2/animation.h"
#include "bf2/model.h"
#include "bf2/odf.h"
#include "bf2/ucfb.h"

namespace swbfo::bf2 {

// Models, skeletons, textures and object classes gathered from several
// munged files: a map's .lvl first, then ingame.lvl for the props every map
// shares (command posts, recharge droids). The first file holding a name
// wins. Names are case-insensitive, as in Battlefront.
class AssetLibrary {
public:
    // Parses and keeps a file's bytes. Throws std::runtime_error if it isn't
    // a ucfb tree.
    void add(std::vector<uint8_t> bytes);
    // Adds only a matching `lvl_` sublevel (e.g. a planet sky inside spa_sky.lvl).
    void add_sublevel(std::vector<uint8_t> bytes, uint32_t sublevel_hash);

    // A model by name, or through a "gmod" of that name (its first LOD).
    const UcfbNode* model(std::string_view name) const;
    const UcfbNode* skeleton(std::string_view model) const;
    const UcfbNode* texture(std::string_view name) const;
    // A model's collision mesh ("coll") and primitives ("prim"), or nullptr.
    const UcfbNode* collision_mesh(std::string_view model) const;
    const UcfbNode* collision_primitives(std::string_view model) const;
    // An animation bank's clips ("zaa_" by name, e.g. a door's
    // AnimationName), or nullptr.
    const UcfbNode* animation_bank(std::string_view name) const;
    const OdfLibrary& classes() const { return classes_; }

    // Leaves a bone's rest turn out of a model's skeleton (its place stays),
    // for every export after: a map turret's yaw node (TurretNodeName),
    // which Battlefront turns to the aim itself. Its stored turn is never
    // seen there: Tatooine's barge turret rests half turned, barrel to the
    // back and its gunner's hp_active_01 in the air before it.
    void unturn_bone(std::string_view model, std::string_view bone);
    // A model's skeleton as read (unturn_bone's bones unturned), or an
    // empty one if it has none.
    Skeleton read_skeleton_of(std::string_view model) const;

private:
    void index(const UcfbNode& node);

    std::deque<std::vector<uint8_t>> files_;
    std::deque<UcfbNode> roots_;
    std::map<std::string, const UcfbNode*> models_, skeletons_, textures_, meshes_, primitives_, banks_;  // lowercase names
    std::map<std::string, std::string> lod_names_;  // gmod -> its first LOD's model
    std::map<std::string, std::set<std::string>> unturned_;  // model -> bones, lowercase
    OdfLibrary classes_;
};

// What export_model wrote.
struct ModelExport {
    int segments = 0;  // segments written (one glTF primitive each)
    int skipped = 0;   // segments without readable vertices (skinned or compressed only)
    std::vector<std::string> missing_textures;
    // The box round what was written, in game space (meaningful without
    // clips: with them, segments are in their bones' spaces).
    std::array<float, 3> min{1e9f, 1e9f, 1e9f};
    std::array<float, 3> max{-1e9f, -1e9f, -1e9f};
    // With a flyer's takeoff clip (named "takeoff", or by its hash
    // 2e85b141, as vehicles.gd finds it): the box round what's drawn at its
    // first frame, its landed pose, in game space, the whole body
    // (dummyroot) held where it rests as the client holds it (admin report
    // 375: the droid starfighter stands on its folded wings, its body 5 m
    // up). `landed` false without one.
    bool landed = false;
    std::array<float, 3> landed_min{1e9f, 1e9f, 1e9f};
    std::array<float, 3> landed_max{-1e9f, -1e9f, -1e9f};
    // What's drawn as it stands landed, triangle by triangle, in game space:
    // its landed pose's (with `landed`), else, exported without clips, its
    // model's own; none for one with clips and no takeoff clip. Engine glows
    // left out. bf2tool export-vehicle makes a flyer's LandedSolid of them
    // (core landed_solids_of: the owner, 2026-12-30, "yes, landed ships
    // should block players").
    // A walker's, exported with clips and sweep_solids: every step's
    // (export_model), and bf2tool makes its Solid of them; a hover
    // vehicle's or turret's (no clips), its model's own (the owner,
    // 2026-12-30: "lets handle speedersm tanks walkers bots and creatures
    // then").
    std::vector<std::array<std::array<float, 3>, 3>> solid_triangles;
};

// A model's own skeleton ("skel": its bones' rest transforms, which an
// exported model's bone nodes rest at) as an animation skeleton, parents
// before children; empty if the model has none. Throws std::runtime_error if
// there's no such model.
AnimationSkeleton model_animation_skeleton(const AssetLibrary& library, std::string_view name);

// A clip to write with a model (export_model), under its name.
struct ModelClip {
    std::string name;
    Animation animation;
};

// How much taller a body stands than `source` (a bank's skeleton): its
// thighs' rest height over the source's; 1 if either lacks thighs.
float hip_height_ratio(const AnimationSkeleton& body, const AnimationSkeleton& source);

// A clip of the human bank (`source`: its skeleton, ingame.lvl's human_0)
// for a body of its own proportions (`body`: model_animation_skeleton's,
// with its hold point). Each bone keeps the body's own length: the clip
// gives turns only (as Battlefront plays a bank on any body, as they are:
// the bodies' rest turns differ from the human's, the rebel soldier's arms
// by 50 degrees, and look right so). The clip's own lengths are the
// human's: played as they were, every body was stretched to a human's
// proportions (Yoda on legs three times as long as his, an Ewok's ankles
// 0.33 m below its feet, a B1's head 0.15 m off its neck). Moved from rest
// as the human's move from theirs, times hip_height_ratio (its legs fold as
// far, being as much shorter): the hips (bone_root), the whole body
// (dummyroot) and the hold point (hp_weapons: a dying soldier's dropped
// gun), each from the body's own rest. Tracks: the clip's, translations for
// those three only.
// With `plant` (the clip, or the human bank's of the same posture for one
// that doesn't move its hips: a droid's crouch, the Magnaguard's stand; on
// `source`), its feet are kept on the floor besides: the hips raised or
// lowered each frame so its lowest foot (ankle or toe) is as far over its
// rest height as `plant`'s is over the source's, times hip_height_ratio
// (every bend of its own legs, a Gungan's long feet, a Gamorrean's short
// thighs, stood it in the floor or over it). Not for a rider's poses (its
// seat holds its hips).
Animation fit_clip_to_body(const AnimationSkeleton& body, const AnimationSkeleton& source, const Animation& clip,
                           const Animation* plant = nullptr);

// Writes model `name` as `<model_dir>/<name>.gltf` (and .bin) in game space,
// which is Battlefront's as it stands (model.h). Each segment is a
// primitive with its own material: its diffuse texture, alpha-tested
// ("hardedged") or blended ("transparent"), double-sided, and its vertex
// colors if any; unlit when it glows or its colors are baked lighting. Diffuse textures are
// written once each, as `<texture_dir>/<name>.png` (lowercase), and listed in
// `textures_written`. With `clips` (a door's opening), each skeleton bone is
// a node of its own holding the segments that hang from it, and each clip is
// a glTF animation moving those nodes; without, one mesh in model space, and
// the bones `bone_rename` names (a weapon's hp_fire) as empty nodes at their
// places in it, under their new names.
// With `override_texture` (a class's OverrideTexture), it takes the place of
// the model's primary texture (its first segment's) wherever that is used:
// how a soldier class recolors a shared model (the Naboo guard's red and
// blue; its own texture isn't shipped at all).
// `extra_bones` (animated only) are added to its skeleton, after its own: a
// hold point for a body without one (General Grievous's).
// `sweep_solids` (animated only; a walker's): its solid_triangles are those
// of its rest pose and of a dozen poses of each of its clips but its fall
// (death*), all of them: where its legs go in any step.
// Throws std::runtime_error if there's no such model.
ModelExport export_model(const AssetLibrary& library, std::string_view name, const std::filesystem::path& model_dir,
                         const std::filesystem::path& texture_dir, std::set<std::string>& textures_written,
                         const std::vector<ModelClip>& clips = {},
                         const std::map<std::string, std::string>& bone_rename = {},
                         std::string_view out_name = {}, std::string_view override_texture = {},
                         const std::vector<ModelBone>& extra_bones = {}, bool sweep_solids = false);

// A model's collision, in its model space (Battlefront coordinates): its
// collision mesh, and its primitives as triangles (boxes, 12-sided
// cylinders, spheres). ASSUMPTION: the mesh stops soldiers, ordnance and
// vehicles; a primitive stops what its name says (CollisionPrimitive::stops),
// and one stopping none of them is left out.
struct CollisionTriangle {
    std::array<float, 3> a, b, c;
    bool soldiers = true;
    bool ordnance = true;
    bool vehicles = true;
};
// What soldiers, ordnance and vehicles meet, as a class lists it
// (SoldierCollision, OrdnanceCollision, VehicleCollision: "collisionmesh" or
// primitives' names, lowercase; "CLEAR" names nothing); a kind its class
// doesn't list meets the mesh and the primitives whose flags stop it.
// Naboo's buildings list their boxes for vehicles only, and the mesh for
// soldiers and ordnance: floors inside the boxes are walked on. A capital
// ship's hangar shield is VehicleCollision CLEAR: starfighters fly through.
// VehicleCollisionOnly names primitives (or the mesh) that stop vehicles and
// nothing else, whatever the other lists or their flags say: Geonosis's
// rock clusters' and crashed Techno Union ship's coarse "p_vehicle" boxes,
// which stopped shots and soldiers well outside the drawn rock and hull.
struct CollisionUse {
    std::optional<std::vector<std::string>> soldiers, ordnance, vehicles;
    std::vector<std::string> vehicles_only;
};
CollisionUse collision_use(const OdfClass& resolved);
std::vector<CollisionTriangle> model_collision(const AssetLibrary& library, std::string_view model,
                                               const CollisionUse& use = {});
// A model's drawn walls (its faces steeper than 60 degrees, but not glowing,
// light or energy surfaces), in its model space, both ways round, stopping
// soldiers only: for a model whose collision leaves out walls it draws
// (Tantive IV's escape pods' hulls), where soldiers walked through them off
// the ship (export-map --drawn-walls).
std::vector<CollisionTriangle> drawn_walls(const AssetLibrary& library, std::string_view model);

// The materials (export_model's names: lowercase diffuse textures) of what a
// vehicle's wheel node (OdfWheel::node) draws: segments hanging from it, or
// skinned to it alone, so a client can scroll them where the node itself
// isn't a mesh of its own (the snail tank's treads are in its skinned body).
// None there (the snail tank's tread segment is skinned to baseroot, not to
// cis_tank_tread_tracks), the texture whose name shares the most words with
// the node's ("track" and "tracks" alike), if it shares more than the
// model's primary texture (the one most of its triangles have) does and no
// other ties it (ASSUMPTION: Battlefront
// finds that segment by the source model it came from, which munging drops).
// Empty if neither finds one, or there's no such model.
std::vector<std::string> wheel_materials(const AssetLibrary& library, std::string_view model, std::string_view node);

// Writes a texture as a PNG. False if the library doesn't have it or no
// stored format can be decoded.
bool export_texture(const AssetLibrary& library, std::string_view name, const std::filesystem::path& path);

// Lowercase, for file names and lookups.
std::string lowercase(std::string_view text);

} // namespace swbfo::bf2
