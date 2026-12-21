#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "common/math.h"

namespace swbfo::swg {

// A world snapshot (.ws, WSNP 0001): the statically placed objects of a
// planet. Objects inside buildings are nested under their building's node.
struct SnapshotNode {
    int32_t id = 0;
    int32_t parent_id = 0;  // 0 for objects placed in the world
    int32_t template_index = 0;
    int32_t cell_index = 0;
    Quat rotation;
    Vec3 position;  // world space for top-level objects, else relative to the cell
    float radius = 0;
    std::string template_name;
};

std::vector<SnapshotNode> parse_world_snapshot(std::span<const uint8_t> bytes);

// How far out a placed object may stand and still be on a planet: Galaxies'
// planets are 16 km across (8 km each way from the middle), their ground at
// most a few hundred metres high or low. A few snapshot objects stand far
// outside that, by mistakes in Galaxies' own data, where nobody ever saw
// them: a wall in Mos Entha (Tatooine, 1525427) at a height of 3,093,066 m
// beside its row's walls at 3.93 m, and a bank terminal in one of Talus's
// Imperial sheds (5315979) 35,000 km out of its cell.
constexpr double snapshot_world_reach = 16384;  // m from the middle along x or z
constexpr double snapshot_height_reach = 8192;  // m above or below 0

// Whether a world position (an object's, top-level or moved with its
// building) is off any planet: not a number, or past those reaches.
bool off_world(Vec3 position);

} // namespace swbfo::swg
