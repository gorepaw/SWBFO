// Galaxies UI markup parsing and style reference resolution (the UI skin's
// export, docs/GALAXIES_UI_SKIN.md).
#include <cstdio>
#include <set>
#include <stdexcept>
#include <string>

#include "swg/ui_skin.h"

using namespace swbfo::swg;

namespace {

int failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                \
        }                                                              \
    } while (0)

void test_markup() {
    const auto roots = parse_ui_markup(
        "\t<Namespace\n\t\tName='Styles'\n\t>\n"
        "\t\t<ImageStyle Name='c' Source='ui_shader_add:ui_ham' SourceRect='1,11,2,20' />\n"
        "\t\t<button OnPress='parent.text.localtext=\\\"\\\"' Style='/Styles.x'>x</button>\n"
        "\t</Namespace>\n");
    CHECK(roots.size() == 1);
    CHECK(roots[0].tag == "namespace");
    CHECK(roots[0].attribute("name") != nullptr && *roots[0].attribute("name") == "Styles");
    CHECK(roots[0].children.size() == 2);
    const UiElement& image = roots[0].children[0];
    CHECK(image.tag == "imagestyle");
    CHECK(*image.attribute("source") == "ui_shader_add:ui_ham");
    CHECK(*image.attribute("sourcerect") == "1,11,2,20");
    const UiElement& button = roots[0].children[1];
    CHECK(button.tag == "button");
    CHECK(button.text == "x");
    CHECK(*button.attribute("style") == "/Styles.x");
    CHECK(button.attribute("onpress")->find("localtext") != std::string::npos);

    bool threw = false;
    try {
        parse_ui_markup("<Page><Text></Page>");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

void test_resolve() {
    const std::set<std::string> known = {"styles", "styles.new", "styles.new.box", "styles.new.box.default.c",
                                         "styles.new.default.c", "styles.palette.alpha_blue"};
    // Relative: the referring element's namespace first, then each above it.
    CHECK(resolve_ui_reference("default.c", "styles.new.box", known) == "styles.new.box.default.c");
    CHECK(resolve_ui_reference("default.c", "styles.new", known) == "styles.new.default.c");
    CHECK(resolve_ui_reference("Default.C", "styles.new.other", known) == "styles.new.default.c");
    // Absolute, case-insensitive.
    CHECK(resolve_ui_reference("/Styles.Palette.Alpha_Blue", "styles.new.box", known) == "styles.palette.alpha_blue");
    CHECK(resolve_ui_reference("/styles.nothing", "styles", known).empty());
    CHECK(resolve_ui_reference("nothing", "styles.new.box", known).empty());
}

} // namespace

int main() {
    test_markup();
    test_resolve();
    if (failures == 0) {
        std::printf("ui_skin_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
