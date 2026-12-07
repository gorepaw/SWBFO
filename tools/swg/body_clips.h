#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace swbfo::swg {

// Galaxies' own clips a body is exported with, besides Battlefront's soldier
// clips (game/rendering/soldier.gd plays them by these names): swimming,
// performing (every dance and instrument), empty-handed and melee. Every
// species gets them (swgtool export-species), and so do Battlefront's bodies,
// the bodysuits (bf2tool export-character --swg, retargeted onto their
// skeletons), so a player in one dances, plays and works as anyone does.
const std::vector<std::string>& galaxies_body_clips();

// Adds to `clips` the `Animation = ` values of an ini (what actions play:
// game/professions/action_looks.ini) that aren't in it yet. Throws
// std::runtime_error if the file can't be read.
void add_clips_from_ini(std::vector<std::string>& clips, const std::filesystem::path& ini);

} // namespace swbfo::swg
