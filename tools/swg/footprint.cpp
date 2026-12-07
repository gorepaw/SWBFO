#include "swg/footprint.h"

#include <stdexcept>

#include "swg/iff.h"

namespace swbfo::swg {

StructureFootprint parse_footprint(std::span<const uint8_t> bytes) {
    const IffNode root = parse_iff_root(bytes);
    if (root.tag != "FOOT") {
        throw std::runtime_error("not a structure footprint (" + root.tag + ")");
    }
    const IffNode* version = nullptr;
    for (const IffNode& child : root.children) {
        if (child.form) {
            version = &child;
            break;
        }
    }
    const IffNode* info = version != nullptr ? version->child("INFO") : nullptr;
    if (info == nullptr) {
        throw std::runtime_error("footprint without INFO");
    }
    StructureFootprint out;
    IffReader r(info->data);
    out.columns = r.i32();
    out.rows = r.i32();
    out.pivot_column = r.i32();
    out.pivot_row = r.i32();
    out.cell_width = r.f32();
    out.cell_height = r.f32();
    if (out.columns <= 0 || out.rows <= 0 || out.columns > 256 || out.rows > 256) {
        throw std::runtime_error("footprint size out of range");
    }
    if (const IffNode* prnt = version->child("PRNT")) {
        IffReader p(prnt->data);
        while (p.remaining() > 0 && int(out.grid.size()) < out.rows) {
            out.grid.push_back(p.cstring());
        }
    }
    out.grid.resize(size_t(out.rows), std::string(size_t(out.columns), 'F'));
    for (std::string& row : out.grid) {
        row.resize(size_t(out.columns), '.');
    }
    return out;
}

} // namespace swbfo::swg
