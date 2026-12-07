#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/heightfield.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

// Player structures (docs/HOUSING.md): houses, harvesters, generators,
// factories and city buildings, placed from deeds onto the planets.

enum class StructureKind : uint8_t { house, guildhall, merchant_tent, harvester, generator, factory, civic };
std::optional<StructureKind> structure_kind_from_name(std::string_view name);
std::string_view structure_kind_name(StructureKind kind);
// Whether it's an installation (harvests, generates or manufactures).
bool is_installation(StructureKind kind);

// A structure type: game/structures/structures.ini's [structure], and what
// swgtool export-structures wrote for it (<id>.structure.ini, <id>.collision).
struct StructureType {
    std::string id;
    std::string name;
    StructureKind kind = StructureKind::house;
    std::string template_name;  // Galaxies' object template
    std::string construction;   // its construction site's template ("" if none)
    std::string style;          // generic, tatooine, naboo, corellia, ... (workbench and quartermasters only)
    int lots = 1;
    double maintenance = 0;     // credits an hour at Standard grade
    int decor_limit = 0;
    double build_seconds = 30;
    // Installations.
    std::string category;  // a harvester's or generator's resource category ("energy" for generators)
    double rate = 0;       // units an hour at 100% concentration
    double hopper = 0;     // units
    double power = 0;      // units an hour drawn
    std::string station;   // a factory's crafting station kind
    // Civic.
    int city_rank = 0;
    std::string function;  // city_hall, bank, cloning, ...

    // From the export (exported false if it hasn't been).
    bool exported = false;
    bool building = false;  // a portal layout: rooms inside
    // The ground it takes, in its own space (game axes, facing +Z): its
    // footprint, its collision's bounds and its terrain layer's flatten
    // areas together. Placement keeps these apart, and the terrain is
    // flattened over it.
    double min_x = 0, min_z = 0, max_x = 0, max_z = 0;
    double top = 0;            // its collision's highest point over its origin
    double clear_radius = 0;   // trees and rocks gone within this of its origin (Galaxies' clearFloraRadius)
    double feather = 4;        // meters the flattened ground blends back over
    int feather_kind = 3;      // TerrainPatch::feather_kind
    MapCollision collision;    // its own space
};

class StructureBook {
public:
    // The structures file, and the export directory (game/imported_assets/
    // structures) whose sidecars and collision fill in each type's ground.
    // A type without an export loads with exported false. Throws
    // std::runtime_error on a malformed file.
    void load(const std::filesystem::path& structures_ini, const std::filesystem::path& export_dir = {});
    void parse(const Ini& ini, const std::string& where);
    // Fills in a type's ground from its export (false if there's none).
    bool load_export(StructureType& type, const std::filesystem::path& export_dir) const;
    // One more type (tools and tests). Throws std::runtime_error on an id listed already.
    void add(StructureType type);

    const std::vector<StructureType>& types() const { return types_; }
    const StructureType* find(std::string_view id) const;
    // Its index in types(), or -1.
    int index_of(std::string_view id) const;

private:
    std::vector<StructureType> types_;
};

// The book for a structures file and export directory, loaded once and
// shared by every server (and client) that asks for the same ones while any
// holds it. Throws as StructureBook::load.
std::shared_ptr<const StructureBook> shared_structure_book(const std::filesystem::path& structures_ini,
                                                           const std::filesystem::path& export_dir);

// A structure standing on a planet.
struct PlacedStructure {
    uint64_t id = 0;   // PersistentId
    int type = -1;     // StructureBook index
    Placement placement;
};

// Structures turn in quarter turns (Galaxies' footprints are grids): yaw for
// a quarter (0..3, about +Y, as Placement's), and the quarter nearest a yaw.
double structure_yaw(int quarter);
int structure_quarter(double yaw);

// Its ground's box in game space where it's placed (axis-aligned: quarter turns).
struct StructureBox {
    double min_x = 0, min_z = 0, max_x = 0, max_z = 0;
    bool overlaps(const StructureBox& o, double gap = 0) const {
        return min_x - gap < o.max_x && max_x + gap > o.min_x && min_z - gap < o.max_z && max_z + gap > o.min_z;
    }
};
StructureBox structure_box(const StructureType& type, const Placement& placement);
// Its collision in game space, for World::set_structures.
StructureCollision structure_collision(const StructureType& type, const Placement& placement, uint64_t id);
// Its flattened ground, for Heightfield::set_patches: the box at the
// placement's height.
TerrainPatch structure_patch(const StructureType& type, const Placement& placement);

// Every standing structure's collision and patches, into a world and its
// terrain (both const, set alike on the server and its clients). Returns
// the terrain's changed area (Heightfield::set_patches).
Heightfield::Area apply_structures(const World& world, const StructureBook& book,
                                   const std::vector<PlacedStructure>& placed);

} // namespace swbfo::core
