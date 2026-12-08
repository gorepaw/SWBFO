#pragma once

#include <filesystem>
#include <iosfwd>
#include <string>

#include "swg/tre_library.h"

namespace swbfo::swg {

// Exports a portalized building (.pob) to <out_dir>/<name>.gltf, .bin, one PNG
// per texture, and <name>.json.
//
// glTF: a root node <name> with one child per cell, named after the cell.
// Each cell node holds its render mesh "<cell>_mesh" and, if the cell has a
// floor, two collision meshes without materials: "<cell>_floor" (walkable
// triangles) and "<cell>_walls" (3 m quads rising from the floor's
// uncrossable boundary edges; doorways and exits to open ground stay open).
//
// JSON sidecar (glTF coordinates): portals (doorway polygons), and per cell
// its portal links (target cell, door style) and lights (ambient, parallel,
// point; color, position, the direction the light travels, attenuation).
//
// SWBFO's changes to the building, if it has any (swg/building_patch.h),
// come with it: its outside cut open, its added cells after Galaxies' (in the
// glTF and the sidecar, their doorways portals to the outside), and its doors,
// each <patched_door_name>.gltf beside it. Galaxies' own doors are placed by
// export-city (their styles are listed here). Collision meshes other than
// floors aren't read. Throws std::runtime_error on failure.
void export_building(TreLibrary& library, const std::string& pob_path, const std::string& name,
                     const std::filesystem::path& out_dir, std::ostream& log);

// The name (and file stem) of a patched building's door, by its index in its patch.
std::string patched_door_name(const std::string& name, size_t index);

} // namespace swbfo::swg
