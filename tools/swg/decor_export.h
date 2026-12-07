#pragma once

#include <filesystem>
#include <iosfwd>

#include "swg/tre_library.h"

namespace swbfo::swg {

// Decor (docs/HOUSING.md, Part 2): Galaxies' furniture as items, and their
// models.

// Writes an item file (game/items/decor.ini) with an [item] (Kind = decor)
// for every furniture template in the library (object/tangible/furniture/
// <style>/shared_*.iff, but its base): Id decor_<style>_<name> (the
// template's file name, "frn_" and "shared_" dropped), Name and
// Description from its string tables (objectName, detailedDescription:
// frn_n, frn_d), Template, a Style comment, CostCredits and SellValue, and
// Container = its volume where it's a storage container (containerType 2:
// the chests, armoires, cabinets, bookcases). Returns how many.
size_t write_decor_catalog(TreLibrary& library, const std::filesystem::path& out_ini, std::ostream& log);

// Exports the model of every decor item (Kind = decor, with a Template) of
// an item catalog (game/items/swg_catalog.ini and its includes) into
// out_dir: <item id>.objects.json and its models in out_dir/models/
// (export_alone's). A piece that fails is logged and skipped. Returns how
// many exported.
size_t export_decor(TreLibrary& library, const std::filesystem::path& catalog_ini,
                    const std::filesystem::path& out_dir, std::ostream& log);

} // namespace swbfo::swg
