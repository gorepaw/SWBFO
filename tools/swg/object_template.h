#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "swg/tre_library.h"

namespace swbfo::swg {

// What an object template (object/.../shared_*.iff) says about how an
// object looks: its appearance (.apt, .msh, .lod, .cmp, .sat, ...) and,
// for a building, its portal layout (.pob). Empty where it names none.
struct SharedObjectTemplate {
    std::string appearance;
    std::string portal_layout;
    std::string client_data;  // .cdf: a person's clothes and hair, sounds, effects
    // A creature's (SCOT) body: the radius and height it collides with,
    // meters; 0 if no template in its chain sets one.
    float collision_radius = 0, collision_height = 0;
    // A creature's sex (SCOT gender: 0 male, 1 female, 2 other); -1 if no
    // template in its chain sets it.
    int gender = -1;
    // A structure's (a player building's, an installation's): its footprint
    // (.sfp), the terrain layer that shapes the ground under it (.lay), and
    // how far round it Galaxies cleared flora (meters; 0 if none set).
    std::string footprint;
    std::string terrain_layer;
    float clear_flora_radius = 0;
    // Its name and description: string table entries (objectName,
    // detailedDescription: "frn_n" / "frn_bed_large"); empty where unset.
    std::string name_table, name_key, description_table, description_key;
    // A container's kind (containerType: 0 none, 1 slotted, 2 volume) and,
    // for a volume container, how much it holds (containerVolumeLimit:
    // Galaxies' furniture chests 50).
    int container_type = 0;
    int container_volume = 0;
};

// What a client data file (.cdf, CLDF) says a person wears: the meshes in
// its WEARs (.lmg or .mgn; a WEAR may hold several, a suit of armor's
// pieces), worn over its appearance. Throws on malformed data.
std::vector<std::string> client_data_wearables(std::span<const uint8_t> bytes);

// Reads the shared template's parameters. A template sets some parameters
// and leaves the rest to the template it derives from (DERV), which is read
// in turn. Throws std::runtime_error if a template can't be read.
//
// Parameter chunks (XXXX) are the parameter's name, a byte saying whether
// this template sets it (0: no, the base's applies), then the value: for a
// file name, a null-terminated string; for a number, a byte saying what
// kind of value follows and, for a single one (' ', the only kind read:
// ASSUMPTION, from the creature templates, where a set radius is a float
// after it), a 32-bit float.
class ObjectTemplates {
public:
    explicit ObjectTemplates(TreLibrary& library) : library_(library) {}
    const SharedObjectTemplate& shared(const std::string& path);
    // From now on, the template at `path` names `layout` as its portal layout
    // in place of its own (export_structures' Layout).
    void set_portal_layout(const std::string& path, const std::string& layout);

private:
    struct Read {
        SharedObjectTemplate values;
        bool has_appearance = false, has_portal_layout = false, has_client_data = false, has_radius = false,
             has_height = false, has_footprint = false, has_terrain_layer = false, has_clear_flora = false,
             has_name = false, has_description = false, has_container_type = false, has_container_volume = false,
             has_gender = false;
        std::string base;
    };
    Read read(const std::string& path);

    TreLibrary& library_;
    std::map<std::string, SharedObjectTemplate> cache_;
};

} // namespace swbfo::swg
