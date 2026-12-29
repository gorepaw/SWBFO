#pragma once

#include <array>
#include <iosfwd>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "common/math.h"
#include "swg/portal_layout.h"
#include "swg/static_mesh.h"
#include "swg/tre_library.h"

namespace swbfo::swg {

// What SWBFO changes in a Galaxies building as it's exported (export_building
// draws it; export-city collides with it, holes the terrain under it and
// places its doors), in SWG building space. So far Tatooine's starport: the
// two gates painted on its back wall, under its rear towers, open, and a
// tunnel from each runs through the tower to the courtyard, the ships' pad,
// which Galaxies let you reach only through the terminal halls; the
// Geonosian Bio-Lab's end cave, whose sill we couldn't walk over; the
// Lucky Despot's gangway, walled along its sides (bug report 138); the
// guild theaters' backstage, out past their back wall (bug report 228); and
// the Imperial guard houses' roof counters (report 353).
struct BuildingPatch {
    // A cell added after Galaxies' own: drawn, walked, lit by its lights.
    struct Cell {
        std::string name;
        StaticMesh mesh;
        FloorMesh floor;
        std::vector<PortalLayout::Light> lights;
        std::vector<std::vector<Vec3>> openings;  // doorway polygons to the outside (cell 0)
    };
    // A door cut from the outside's own mesh (a gate's painted leaves): its
    // mesh around `origin`, sliding by `slide` when someone is within
    // `radius` m of it (rendering/swg_city.gd's doors).
    struct Door {
        StaticMesh mesh;
        Vec3 origin;
        Vec3 slide;
        float open_time = 1, close_time = 1, radius = 3;
    };

    // Whether `outside` and `outside_floor` stand for cell 0's own (else
    // Galaxies' outside is kept).
    bool has_outside = false;
    StaticMesh outside;       // cell 0's drawn mesh, with the openings cut through it
    FloorMesh outside_floor;  // cell 0's floor, crossable where it meets the new cells
    // Floors of Galaxies' own cells changed, by cell index (not the outside's).
    std::map<size_t, FloorMesh> floors;
    // Parts of Galaxies' own rooms drawn only while the camera is in one of
    // the building's rooms, by cell index (not the outside's): where a room
    // reaches out past the building's outside. Galaxies draws a room from
    // outside only through its portals, so nothing of it showed past its
    // walls; ours draws rooms whole. `meshes` holds the rest of each such
    // cell's mesh, drawn always; `beyond` the parts cut from it, its
    // <cell>_beyond glTF node (rendering/swg_building.gd).
    std::map<size_t, StaticMesh> meshes, beyond;
    std::vector<Cell> cells;
    std::vector<Door> doors;
};

// The patch for a building (its .pob path; `layout` is that file's), or
// nullopt if SWBFO keeps Galaxies' building as it is. Notes what it did,
// and anything in Galaxies' data that didn't match what it expects, to `log`.
std::optional<BuildingPatch> patch_building(TreLibrary& library, const std::string& pob_path,
                                            const PortalLayout& layout, std::ostream& log);

// A convex volume: the points behind all of its planes (dot(normal, p) <= offset).
struct ConvexVolume {
    struct Plane {
        Vec3 normal;  // unit, pointing out of the volume
        float offset = 0;
    };
    std::vector<Plane> planes;

    // A prism: a convex polygon in x, z (either winding) from height y0 up to y1.
    static ConvexVolume prism(const std::vector<std::array<float, 2>>& polygon, float y0, float y1);
};

// Cuts `volume` out of every triangle of `mesh` (a triangle that crosses it
// is split, its normals and texture coordinates carried along the cut). A
// face lying on one of its planes stays. What it cut out goes to `removed`,
// one part per part cut, if given.
void cut_volume(StaticMesh& mesh, const ConvexVolume& volume, StaticMesh* removed = nullptr);

// Makes the floor's walls along the segment a-b crossable: each uncrossable
// boundary edge lying on it, split where the segment starts or stops partway
// along it. Returns how many metres were opened.
float open_floor_edge(FloorMesh& floor, Vec3 a, Vec3 b);

} // namespace swbfo::swg
