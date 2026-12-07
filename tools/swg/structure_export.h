#pragma once

#include <filesystem>
#include <iosfwd>
#include <string>
#include <vector>

#include "swg/footprint.h"
#include "swg/terrain.h"
#include "swg/tre_library.h"

namespace swbfo::swg {

// A rectangle or circle of a structure's terrain layer, in game space
// relative to the structure (Galaxies' x mirrored): where the ground is set
// to the structure's height (flatten) or where flora is cleared.
struct StructureArea {
    bool circle = false;
    double min_x = 0, min_z = 0, max_x = 0, max_z = 0;  // a rectangle's
    double center_x = 0, center_z = 0, radius = 0;      // a circle's
    Feather feather = Feather::linear;
    double feather_amount = 0;  // fraction of the half size (TerrainBoundary::amount)
    double height = 0;          // a flatten's: meters over the structure's origin
};

// What a structure's terrain layer does: its height affectors' boundaries
// (flatten), and its flora removers' (clear). ASSUMPTION: a structure layer
// sets heights relative to where the structure stands (its constant is 0 in
// every player structure's), and only replace (operation 0) is meant.
struct StructureTerrain {
    std::vector<StructureArea> flatten;
    std::vector<StructureArea> clear;
};
StructureTerrain structure_terrain(const std::vector<TerrainLayer>& layers);

// Exports every [structure] of a structures file (game/structures/
// structures.ini, docs/HOUSING.md) into out_dir:
//
// - <id>.objects.json, <id>.collision, <id>.lifts: as export_city writes a
//   town's, for the structure alone standing at the origin, facing +Z
//   (game space). <id>_construction.* the same for its construction site.
//   Models go into out_dir/models/ (paths relative to out_dir).
// - <id>.structure.ini (core::Ini; read by core::StructureBook): [structure]
//   its template, construction site, whether it's a building, Galaxies'
//   flora clearing radius, the bounds of its collision (game space, meters:
//   min x, min z, max x, max z) and top; [footprint] the .sfp grid (columns,
//   rows, pivot, cell size, a Row line each); a [flatten] or [clear] per area
//   of its terrain layer (StructureTerrain: its TerrainLayer, else its
//   template's, which the client templates leave empty).
//
// A footprint's cell (column c, row r) covers, in game space around the
// structure, x from -(c - pivot column + 0.5) to -(c - pivot column - 0.5)
// cell widths (Galaxies' x mirrored) and z from (r - pivot row - 0.5) to
// (r - pivot row + 0.5) cell heights: worked out from the houses' collision
// bounds (an uneven Naboo house in each direction). Installations' footprints
// are smaller than their models.
//
// A structure that fails is logged and skipped. Returns how many exported.
size_t export_structures(TreLibrary& library, const std::filesystem::path& structures_ini,
                         const std::filesystem::path& out_dir, std::ostream& log);

// Exports one object template standing at the origin as `name`: its
// <name>.objects.json, .collision and .lifts in out_dir, its models in
// out_dir/models/ (export_city's, for it alone). False if nothing was
// placed. (A structure's export, and a decor piece's.)
bool export_alone(TreLibrary& library, const std::string& template_name, const std::filesystem::path& out_dir,
                  const std::string& name, std::ostream& log);

// Exports one object template standing at the origin as `name`: its
// <name>.objects.json, .collision and .lifts in out_dir, its models in
// out_dir/models/ (export_city's, for it alone). False if nothing was
// placed. (A structure's export, and a decor piece's.)
bool export_alone(TreLibrary& library, const std::string& template_name, const std::filesystem::path& out_dir,
                  const std::string& name, std::ostream& log);

} // namespace swbfo::swg
