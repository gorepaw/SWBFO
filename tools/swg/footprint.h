#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace swbfo::swg {

// A structure footprint (footprint/*.sfp, FOOT 0000): the grid of ground a
// structure takes. INFO: columns, rows, the pivot cell (column, row: where
// the structure's origin is), and each cell's width and height in meters.
// PRNT: a row of characters per grid row. ASSUMPTION, from the player
// houses: 'F' is the structure's own ground, 'H' ground it keeps clear (a
// porch, a yard), '.' none.
struct StructureFootprint {
    int columns = 0, rows = 0;
    int pivot_column = 0, pivot_row = 0;
    float cell_width = 0, cell_height = 0;
    std::vector<std::string> grid;  // rows, each `columns` characters
};

// Throws std::runtime_error on malformed data.
StructureFootprint parse_footprint(std::span<const uint8_t> bytes);

} // namespace swbfo::swg
