// Installing: the setup overlay, choosing the folder, moving and removing an
// install (in a temp folder; no registry or shortcuts).

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "install.h"

namespace fs = std::filesystem;
using namespace swbfo::launcher;

namespace {

int failures = 0;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                \
        }                                                              \
    } while (0)

void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

fs::path scratch(const char* name) {
    const fs::path dir = fs::temp_directory_path() / "swbfo_install_test" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void test_overlay() {
    const fs::path dir = scratch("overlay");
    const std::string exe = std::string("MZ fake launcher\0bytes", 22);
    const std::string cfg = "# SWBFO launcher\nchannel = stable\nurl = https://example.invalid/public\n";
    write(dir / "plain.exe", exe);
    write(dir / "SWBFO-Setup.exe", exe + overlay_bytes(cfg));

    CHECK(!read_overlay(dir / "plain.exe"));
    const auto o = read_overlay(dir / "SWBFO-Setup.exe");
    CHECK(o && o->cfg == cfg && o->exe_size == exe.size());

    // The installed copy is the launcher alone: its hash matches the manifest's.
    CHECK(copy_launcher(dir / "SWBFO-Setup.exe", dir / "out" / "launcher.exe").empty());
    CHECK(read(dir / "out" / "launcher.exe") == exe);
    CHECK(copy_launcher(dir / "plain.exe", dir / "out" / "launcher.exe").empty());
    CHECK(read(dir / "out" / "launcher.exe") == exe);

    // A truncated or lying trailer isn't an overlay.
    std::string bad = exe + overlay_bytes(cfg);
    bad[bad.size() - 12] = '\x7f';  // a length past the file's start
    bad[bad.size() - 11] = '\x7f';
    write(dir / "bad.exe", bad);
    CHECK(!read_overlay(dir / "bad.exe"));
}

void test_install_target() {
    const fs::path dir = scratch("target");
    CHECK(install_target(dir / "missing") == dir / "missing");
    fs::create_directories(dir / "empty");
    CHECK(install_target(dir / "empty") == dir / "empty");
    write(dir / "games" / "other.txt", "x");
    CHECK(install_target(dir / "games") == dir / "games" / "SWBFO");
    write(dir / "Swbfo" / "launcher.exe", "x");
    CHECK(install_target(dir / "Swbfo") == dir / "Swbfo");

    CHECK(same_folder(dir / "a" / ".." / "games", dir / "GAMES\\"));
    CHECK(folder_within(dir / "games" / "SWBFO", dir / "games"));
    CHECK(!folder_within(dir / "games2", dir / "games"));
    CHECK(default_install_dir().filename() == "SWBFO");
}

// An install made the old way, in a folder shared with other things.
fs::path make_old_install(const fs::path& dir) {
    write(dir / "launcher.exe", "launcher");
    write(dir / "launcher.cfg", "channel = stable\n");
    write(dir / "game" / "project.godot", "godot");
    write(dir / "game" / "imported_assets" / "a.res", std::string(1000, 'a'));
    write(dir / "tools" / "recipe.json", "{}");
    write(dir / "state" / "setup.json", "{}");
    write(dir / "state" / "account.dat", "secret");
    write(dir / "README.txt", "published at the top level");
    write(dir / "state" / "installed.json",
          R"({"format":1,"channel":"stable","version":"1","min_launcher":1,"files":[)"
          R"({"path":"launcher.exe","sha256":"0000000000000000000000000000000000000000000000000000000000000000","size":8},{"path":"README.txt","sha256":"0000000000000000000000000000000000000000000000000000000000000000","size":26}]})");
    write(dir / "holiday.jpg", "not ours");
    return dir;
}

void test_entries_and_move() {
    const fs::path from = make_old_install(scratch("move") / "Downloads");
    const auto entries = install_entries(from);
    CHECK((entries == std::vector<std::string>{"README.txt", "game", "launcher.cfg", "state", "tools"}));
    CHECK(holds_install(from));

    const fs::path to = from.parent_path() / "Programs" / "SWBFO";
    CHECK(!move_install(from, from / "inside").empty());  // into itself
    CHECK(move_install(from, to).empty());
    CHECK(read(to / "game" / "project.godot") == "godot");
    CHECK(read(to / "README.txt") == "published at the top level");
    CHECK(fs::exists(to / "state" / "installed.json"));
    CHECK(!holds_install(from));
    CHECK(fs::exists(from / "launcher.exe"));  // the running one: copied, not moved
    CHECK(read(from / "holiday.jpg") == "not ours");
    CHECK(install_bytes(to) > 1000);

    // Never over another install.
    const fs::path again = make_old_install(scratch("move2"));
    CHECK(!move_install(again, to).empty());
    CHECK(fs::exists(again / "game" / "project.godot"));
}

void test_remove() {
    const fs::path a = make_old_install(scratch("remove") / "SWBFO");
    CHECK(remove_install(a, false).empty());
    CHECK(fs::exists(a / "holiday.jpg"));  // not ours: stays, and so does the folder
    CHECK(!fs::exists(a / "launcher.exe") && !fs::exists(a / "game") && !fs::exists(a / "state"));
    CHECK(!fs::exists(a / "README.txt"));

    const fs::path b = make_old_install(scratch("keep") / "SWBFO");
    fs::remove(b / "holiday.jpg");
    CHECK(remove_install(b, true).empty());
    CHECK(fs::exists(b / "game" / "imported_assets" / "a.res"));
    CHECK(!fs::exists(b / "game" / "project.godot"));
    CHECK(fs::exists(b / "state" / "setup.json"));
    CHECK(!fs::exists(b / "state" / "account.dat"));
    CHECK(!fs::exists(b / "launcher.exe") && !fs::exists(b / "launcher.cfg") && !fs::exists(b / "tools"));

    const fs::path c = make_old_install(scratch("all") / "SWBFO");
    fs::remove(c / "holiday.jpg");
    CHECK(remove_install(c, false).empty());
    CHECK(!fs::exists(c));  // empty: gone
}

} // namespace

int main() {
    test_overlay();
    test_install_target();
    test_entries_and_move();
    test_remove();
    fs::remove_all(fs::temp_directory_path() / "swbfo_install_test");
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("install_test: ok\n");
    return 0;
}
