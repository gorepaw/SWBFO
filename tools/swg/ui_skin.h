#pragma once

#include <filesystem>
#include <iosfwd>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "swg/tre_library.h"

namespace swbfo::swg {

// Galaxies' UI markup (ui/*.inc, ui/*.ui): nested <Tag Key='value'>
// elements, self-closing or with children and text, values single-quoted
// (a backslash keeps the next character in the value). Tags and keys are
// case-insensitive in Galaxies' files, so both are lowercased here; values
// keep their case.
struct UiElement {
    std::string tag;
    std::vector<std::pair<std::string, std::string>> attributes;  // in file order
    std::vector<UiElement> children;
    std::string text;  // what's between its tags, outside its children

    // The value of `key` (lowercase), or null.
    const std::string* attribute(std::string_view key) const;
};

// The top-level elements of `text`. Throws std::runtime_error where a tag
// doesn't close.
std::vector<UiElement> parse_ui_markup(std::string_view text);

// The object a style reference names, as Galaxies finds it: "/A.b" from the
// root; anything else in `scope` (the referring element's namespace, as a
// dotted path), then in each namespace above it. Paths are lowercase. ""
// if `known` has none of them.
std::string resolve_ui_reference(std::string_view ref, std::string_view scope, const std::set<std::string>& known);

// The Galaxies UI skin (docs/GALAXIES_UI_SKIN.md): writes out_dir/skin.json
// and the textures it uses as out_dir/textures/*.png. skin.json holds
//  - "styles": every style element of ui/ui_styles.inc by tag
//    (imagestyle, rectanglestyle, buttonstyle, sliderbarstyle, ...), each by
//    its lowercase dotted path ("styles.new.whitebox_palw.rs_default"), with
//    its attributes, references resolved to paths. An imagestyle's Source
//    is a texture name; a "ui_shader_add:" (or other) prefix becomes its
//    "blend".
//  - "palettes": each palette by lowercase name, keys lowercase.
//  - "textures": each texture's [width, height].
//  - "fonts": every ui/font/*.inc (not the Japanese ones) by its TextStyle
//    name ("verdana_12"), in bf2tool export-hud's form: line_height, pages
//    (texture names) and glyphs [code, page, advance, x0, x1, y0, y1, u0,
//    u1, v0, v1].
// Logs and skips a texture it can't read. Returns how many styles it wrote.
size_t export_ui_skin(TreLibrary& library, const std::filesystem::path& out_dir, std::ostream& log);

} // namespace swbfo::swg
