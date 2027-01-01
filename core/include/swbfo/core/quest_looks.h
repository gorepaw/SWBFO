#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/vec3.h"

namespace swbfo::core {

struct HubConfig;
class World;

// Quest objects' looks (admin reports 345-347, the owner, 2026-12-28: Pod
// Retrieval's droid motivator was drawn as a 29 m Lucky Despot engine, the
// player inside it). A use step's object (its Template), and a dungeon
// panel's (a [gate]'s, [exit]'s, ... PanelLook), is drawn by the client
// (hub_ui.gd _quest_object_model) as its template's model in the bake's
// .objects.json, as modeled: these say what that model is, how big, and
// whether that's a sane size for a quest object.

// A model's box in its own space (game frame, meters, its origin where the
// quest object stands).
struct ModelBounds {
    Vec3 lo, hi;
    Vec3 size() const { return hi - lo; }
    double largest() const;
};

// A glTF's box: every mesh's POSITION min/max through its node's transform.
// nullopt if it can't be read.
std::optional<ModelBounds> gltf_bounds(const std::filesystem::path& gltf);

// The models a bake's quest objects can be drawn with: <bake>.objects.json's
// placed objects (not buildings, particles or creatures) and its "looks"
// (exported for the quests alone), by template, as hub_ui.gd's
// _look_model_file reads them.
class LookModels {
public:
    explicit LookModels(const std::filesystem::path& bake);  // none there: no models
    // The model a look is drawn with: the first of a ;-separated list the
    // bake has. Empty: none (the client draws a small hologram).
    std::filesystem::path model_for(std::string_view look) const;
    bool empty() const { return models_.empty(); }

private:
    std::map<std::string, std::filesystem::path> models_;
};

// A sane size for a quest object (a crate, a terminal, a datapad, a wreck's
// part): no bigger than this any way (a building-sized model is scenery,
// not something to pull a part from)...
inline constexpr double quest_object_most = 10.0;  // m
// ...and no smaller than this its largest way (a data disk, 8 cm, is lost
// in the grass).
inline constexpr double quest_object_least = 0.15;  // m
// And it can be used from outside it: one of its sides within its reach (the
// step's Radius, a panel's 4 m), less a body's radius.
inline constexpr double quest_object_body = 0.4;  // m

// What's wrong with a quest object's size, used from `reach` m: "" if
// nothing ("giant: 29.0 m", "tiny: 0.08 m", "used from inside it: its
// nearest side 7.6 m out, reach 3 m").
std::string quest_object_size_fault(const ModelBounds& bounds, double reach);
// The scale that draws it at a sane size: 1 if it is one (hub_ui.gd's
// quest_object_scale does the same, the client's guard).
double quest_object_fit_scale(const ModelBounds& bounds, double reach);

// Where a quest object stands (hub_ui.gd _update_quest_objects asks the
// client for it; hub_audit --quests checks it), game space. One with a height
// (a room's, a cave's): the first surface down from 1.5 m over it, at most
// 30 m under it, else that height. One without: the first surface down from
// a little over the terrain (Hub's floor_reach, which the hub stands its
// people by: at least 7.8 m on Mos Eisley's low ground, for its raised
// floors) with quest_object_headroom clear over it, else the terrain.
// Never anything higher, whoever looks: the client cast down from 3 m over
// the player when it first came within 160 m, so from a dune top the Shock
// Rods' Sarlacc drum stood on the pit's unseen rim floor
// (poi_tato_sarlacc_collision), 21 m over the sand (admin report 390).
inline constexpr double quest_object_headroom = 1.0;  // m
Vec3 quest_object_floor(const World& world, Vec3 at, bool has_height);
// Where anything drawn that's placed with no height stands, at game-space
// (x, z): the rule quest_object_floor uses for one without a height, and the
// one swgtool export-city stands a hub file's [place]s, [service]s,
// [vendor]s and war terminals by when they give no Height (before, the
// terrain under its Position, even under a floor in reach; none of 2026-12-31's
// stood so): the first surface down from a little over the terrain (the
// hub's floor_reach) with quest_object_headroom clear over it, else the
// terrain. A floor higher than that (a raised plaza) needs a Height:
// swbfo_hub_audit --placements lists anyone stood under one (UNDER A FLOOR),
// and tools/test/placement_gate.py runs it before each release.
Vec3 placed_floor(const World& world, double x, double z);

// Where a quest object on its floor (quest_object_floor) is drawn, as the
// client stands it (admin report 283, the owner, of the Darklighter cave's
// terminals: "make sure these are all more up against a wall"): its back to
// the nearest wall within quest_wall_reach, set back against it
// (quest_wall_gap off, at the least of its knee, waist and head height,
// across its width), facing out; in the open, as it was. A wall counts only
// where it's as wide as the object: casts quest_wall_half_width to each side
// hit it too (within quest_wall_reach + 0.5 m), so not a door's jamb with
// the doorway beside it (player report 399: an antenna panel stood in a
// bunker's doorway, backed onto its frame). Galaxies' terminals are made
// that way: the model's back is its origin and its screen faces +Z. `yaw`
// is Godot's rotation.y (atan2(-toward.x, -toward.z)).
inline constexpr double quest_wall_reach = 1.5;        // m
inline constexpr double quest_wall_gap = 0.05;         // m
inline constexpr double quest_wall_half_width = 0.5;   // m
struct QuestObjectStand {
    Vec3 at;
    double yaw = 0;
    bool against_wall = false;
    Vec3 toward{};  // to the wall behind it (flat, unit), when against one
};
QuestObjectStand quest_object_against_wall(const World& world, Vec3 floor_at);

// Every quest object a hub draws: its planet's use steps' objects (instance
// "") or an instance's (the steps aboard it), and its panels.
struct QuestObjectSpot {
    std::string where;  // "<quest id> step <n>" or "panel <gate>"
    std::string name;   // the object's
    std::string look;   // its Template (or PanelLook)
    double reach = 0;   // how near it's used from
};
std::vector<QuestObjectSpot> quest_object_spots(const HubConfig& hub, std::string_view planet,
                                                std::string_view instance = {});

} // namespace swbfo::core
