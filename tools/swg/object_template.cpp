#include "swg/object_template.h"

#include <algorithm>
#include <stdexcept>
#include <vector>

#include "swg/iff.h"
#include "swg/manifest.h"

namespace swbfo::swg {

namespace {

// Every parameter chunk under `node`, depth first; and the first base
// template named (DERV).
void scan(const IffNode& node, std::vector<const IffNode*>& parameters, std::string& base) {
    for (const IffNode& child : node.children) {
        if (child.form) {
            if (child.tag == "DERV") {
                if (const IffNode* name = child.child("XXXX"); name != nullptr && base.empty()) {
                    base = IffReader(name->data).cstring();
                }
                continue;
            }
            scan(child, parameters, base);
        } else if (child.tag == "XXXX") {
            parameters.push_back(&child);
        }
    }
}

} // namespace

ObjectTemplates::Read ObjectTemplates::read(const std::string& path) {
    const std::vector<uint8_t> bytes = library_.read(path);
    const IffNode root = parse_iff_root(bytes);
    std::vector<const IffNode*> parameters;
    Read out;
    scan(root, parameters, out.base);
    for (const IffNode* parameter : parameters) {
        // Skipped: empty chunks, and a list's item markers, which aren't
        // named parameters ("\x01VCCP" between a customization list's items,
        // no terminator: the dressed officers' _m_2 to _m_6 have them).
        if (std::find(parameter->data.begin(), parameter->data.end(), uint8_t(0)) == parameter->data.end()) {
            continue;
        }
        IffReader r(parameter->data);
        const std::string name = r.cstring();
        // A file name parameter: where it goes, and its flag.
        std::string* file = nullptr;
        bool* has_file = nullptr;
        float* number = nullptr;
        bool* has_number = nullptr;
        // A string id (table and key) or a whole number: set here or not.
        if (name == "objectName" || name == "detailedDescription") {
            if (r.remaining() == 0 || r.u8() == 0 || r.remaining() < 1) continue;
            r.u8();
            std::string table = r.cstring();
            if (r.remaining() == 0) continue;
            r.u8();
            std::string key = r.cstring();
            if (name == "objectName") {
                out.values.name_table = std::move(table), out.values.name_key = std::move(key);
                out.has_name = true;
            } else {
                out.values.description_table = std::move(table), out.values.description_key = std::move(key);
                out.has_description = true;
            }
            continue;
        }
        if (name == "containerType" || name == "containerVolumeLimit" || name == "gender") {
            if (r.remaining() < 6 || r.u8() == 0 || r.u8() != ' ') continue;
            const int value = r.i32();
            if (name == "gender") {
                out.values.gender = value, out.has_gender = true;
            } else if (name == "containerType") {
                out.values.container_type = value, out.has_container_type = true;
            } else {
                out.values.container_volume = value, out.has_container_volume = true;
            }
            continue;
        }
        if (name == "appearanceFilename") {
            file = &out.values.appearance, has_file = &out.has_appearance;
        } else if (name == "portalLayoutFilename") {
            file = &out.values.portal_layout, has_file = &out.has_portal_layout;
        } else if (name == "clientDataFile") {
            file = &out.values.client_data, has_file = &out.has_client_data;
        } else if (name == "structureFootprintFileName") {
            file = &out.values.footprint, has_file = &out.has_footprint;
        } else if (name == "terrainModificationFileName") {
            file = &out.values.terrain_layer, has_file = &out.has_terrain_layer;
        } else if (name == "collisionRadius") {
            number = &out.values.collision_radius, has_number = &out.has_radius;
        } else if (name == "collisionHeight") {
            number = &out.values.collision_height, has_number = &out.has_height;
        } else if (name == "clearFloraRadius") {
            number = &out.values.clear_flora_radius, has_number = &out.has_clear_flora;
        } else {
            continue;
        }
        if (r.remaining() == 0 || r.u8() == 0) {
            continue;  // not set here
        }
        if (number != nullptr) {
            if (r.remaining() >= 5 && r.u8() == ' ') {
                *number = r.f32();
                *has_number = true;
            }
            continue;
        }
        *file = normalize_path(r.cstring());
        *has_file = true;
    }
    return out;
}

void ObjectTemplates::set_portal_layout(const std::string& path, const std::string& layout) {
    SharedObjectTemplate values = shared(path);  // (a copy: the cache's entry is replaced)
    values.portal_layout = normalize_path(layout);
    cache_[normalize_path(path)] = std::move(values);
}

const SharedObjectTemplate& ObjectTemplates::shared(const std::string& path_in) {
    const std::string path = normalize_path(path_in);
    if (const auto it = cache_.find(path); it != cache_.end()) {
        return it->second;
    }
    Read r = read(path);
    SharedObjectTemplate values = r.values;
    // What this template leaves unset comes from its base, and so on.
    const auto take = [](bool& has, auto& value, bool base_has, const auto& base_value) {
        if (!has && base_has) {
            value = base_value;
            has = true;
        }
    };
    std::string base = r.base;
    for (int depth = 0; !base.empty() && depth < 16; ++depth) {
        if (!library_.contains(normalize_path(base))) {
            break;
        }
        const Read b = read(normalize_path(base));
        take(r.has_appearance, values.appearance, b.has_appearance, b.values.appearance);
        take(r.has_portal_layout, values.portal_layout, b.has_portal_layout, b.values.portal_layout);
        take(r.has_client_data, values.client_data, b.has_client_data, b.values.client_data);
        take(r.has_radius, values.collision_radius, b.has_radius, b.values.collision_radius);
        take(r.has_height, values.collision_height, b.has_height, b.values.collision_height);
        take(r.has_footprint, values.footprint, b.has_footprint, b.values.footprint);
        take(r.has_terrain_layer, values.terrain_layer, b.has_terrain_layer, b.values.terrain_layer);
        take(r.has_clear_flora, values.clear_flora_radius, b.has_clear_flora, b.values.clear_flora_radius);
        if (!r.has_name && b.has_name) {
            values.name_table = b.values.name_table, values.name_key = b.values.name_key;
            r.has_name = true;
        }
        if (!r.has_description && b.has_description) {
            values.description_table = b.values.description_table;
            values.description_key = b.values.description_key;
            r.has_description = true;
        }
        take(r.has_container_type, values.container_type, b.has_container_type, b.values.container_type);
        take(r.has_container_volume, values.container_volume, b.has_container_volume, b.values.container_volume);
        take(r.has_gender, values.gender, b.has_gender, b.values.gender);
        base = b.base;
    }
    return cache_.emplace(path, values).first->second;
}

std::vector<std::string> client_data_wearables(std::span<const uint8_t> bytes) {
    const IffNode root = parse_iff_root(bytes);
    if (root.tag != "CLDF") {
        throw std::runtime_error("not a client data file (" + root.tag + ")");
    }
    std::vector<std::string> wearables;
    for (const IffNode& version : root.children) {
        if (!version.form) {
            continue;
        }
        for (const IffNode* wear : version.children_with("WEAR")) {
            for (const IffNode* mesh : wear->children_with("MESH")) {  // a suit of armor: a mesh per piece
                wearables.push_back(normalize_path(IffReader(mesh->data).cstring()));
            }
        }
    }
    return wearables;
}

} // namespace swbfo::swg
