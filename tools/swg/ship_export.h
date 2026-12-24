#pragma once

#include <filesystem>
#include <ostream>
#include <string>
#include <vector>

#include "swg/tre_library.h"

namespace swbfo::swg {

// One of Jump to Lightspeed's player ships, to be exported as a chassis
// (docs/SHIPS.md Part 7).
struct ShipExportEntry {
    std::string id;      // our name: swg_ship_<name>
    std::string player;  // the player template's name: object/ship/player/shared_<player>.iff
};

// Galaxies' starships to Battlefront II's scale (life size): x0.78.
inline constexpr float ship_export_scale = 0.78f;

// The ships docs/SHIPS.md Part 7 brings in, in its order.
const std::vector<ShipExportEntry>& galaxies_player_ships();

// Exports one ship into <out_root>/<id>/:
//   <id>.gltf          the body, then every piece its chassis table can show
//                      (engines, boosters, guns, missile pods), each a node
//                      "piece_<piece>" already placed on its hardpoint; the
//                      body's hardpoints as nodes "hp_<name>" and each piece's
//                      as "hp_<piece>_<name>"
//   <id>_cockpit.gltf  its cockpit (the frame drawn round a first-person
//                      pilot), if it has one
//   <id>.json          what's where: the pieces by slot (each with the
//                      Galaxies components that show it), the hardpoints,
//                      the box, the cockpit
// Coordinates are glTF's (x mirrored from Galaxies'). Writes a line about
// the ship to `log`. Throws std::runtime_error if the ship can't be read.
void export_ship(TreLibrary& library, const ShipExportEntry& entry, const std::filesystem::path& out_root,
                 std::ostream& log);

} // namespace swbfo::swg
