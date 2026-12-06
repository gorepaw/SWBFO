#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace swbfo::core {

// Galaxies' collidable flora on a planet (its trees and rocks), as `swgtool
// export-flora` grows it from the terrain's flora affectors: where each one
// stands, which model, and how big. The client draws them from it
// (game/rendering/swg_flora.gd) and the server and clients collide with them
// (World::set_flora), each an upright cylinder from the ground: its model's
// trunk, scaled.
//
// In Galaxies coordinates (x not mirrored: the game's x is -x), filed in
// square cells `cell` m across: cell (i, j) holds those with x in
// [(cell_x0 + i) * cell, + cell) and z likewise from cell_z0.
struct FloraTrunks {
    struct Model {
        std::string name;    // its glTF (in <bake>_flora/)
        float radius = 0;    // its trunk's, m (0: nothing to collide with)
        float height = 0;    // m, from the ground
    };
    struct Instance {
        uint16_t x = 0;      // across its cell: x / 65535 of `cell`
        uint16_t z = 0;
        uint8_t model = 0;   // into models
        uint8_t scale = 64;  // its size: scale / 64
    };
    double cell = 96;
    int cell_x0 = 0, cell_z0 = 0;
    int cells_w = 0, cells_h = 0;
    std::vector<Model> models;
    std::vector<uint32_t> offsets;     // cell c's instances: [offsets[c], offsets[c + 1]), c = j * cells_w + i
    std::vector<Instance> instances;

    // Where an instance of cell (i, j) stands (Galaxies x, z).
    double x_of(int i, const Instance& in) const { return (cell_x0 + i + in.x / 65535.0) * cell; }
    double z_of(int j, const Instance& in) const { return (cell_z0 + j + in.z / 65535.0) * cell; }
    static double scale_of(const Instance& in) { return in.scale / 64.0; }
};

// <bake>.trees
std::filesystem::path flora_trunks_path(const std::filesystem::path& bake);

// The file: "SWTR", version (1), cell size (f32), cell_x0, cell_z0,
// cells_w, cells_h (i32), the model count (u32) and each model (name: u8
// length and bytes; radius, height: f32), the offsets (u32, cells + 1),
// then the instances (u16 x, u16 z, u8 model, u8 scale). Little-endian.
// Throws std::runtime_error if it can't be written or read.
void save_flora_trunks(const std::filesystem::path& path, const FloraTrunks& trunks);
FloraTrunks load_flora_trunks(const std::filesystem::path& path);

} // namespace swbfo::core
