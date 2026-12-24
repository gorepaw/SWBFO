// The extractor's pieces on synthetic folders (no game data): command-line
// quoting, recipes, resuming, folder classification.

#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include "extract/discovery.h"
#include "extract/process.h"
#include "extract/recipe.h"

namespace fs = std::filesystem;
using namespace swbfo::extract;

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

void test_command_line_round_trips() {
    const std::vector<std::string> argv = {"C:\\a b\\tool.exe", "plain", "", "with space", "quote\"inside",
                                           "trail\\", "C:\\dir with space\\", "back\\\\\"slash", "ünïcode"};
    int n = 0;
    wchar_t** parsed = CommandLineToArgvW(command_line(argv).c_str(), &n);
    CHECK(n == int(argv.size()));
    for (int i = 0; i < n && i < int(argv.size()); ++i) {
        CHECK(narrow(parsed[i]) == argv[size_t(i)]);
    }
    LocalFree(parsed);
}

void test_recipe_runs_and_resumes() {
    const fs::path root = fs::temp_directory_path() / "swbfo_extract_test";
    fs::remove_all(root);
    wchar_t system[MAX_PATH] = {};
    GetSystemDirectoryW(system, MAX_PATH);
    const std::string cmd = path_utf8(fs::path(system) / "cmd.exe");
    // Step 1 writes a file under the install dir; step 2 writes into {scratch}
    // and the recipe copies it out; step 3 fails.
    std::string json = R"({"format": 1, "commit": "abc", "steps": [
      {"phase": "bf2", "label": "one", "key": "k1", "argv": [")" + cmd + R"(", "/c", "echo {bf2}> out1.txt"]},
      {"phase": "bf2", "label": "two", "key": "k2", "argv": [")" + cmd + R"(", "/c", "echo two> {scratch}\\two.ini"],
       "copy": {"from": "{scratch}\\two.ini", "to_dir": "maps\\x"}},
      {"phase": "swg", "label": "three", "key": "k3", "argv": [")" + cmd + R"(", "/c", "exit 3"]}
    ], "required": ["out1.txt", "maps\\x\\two.ini", "terrain\\bake", "nothing.txt"]})";
    // JSON wants the command path's backslashes escaped.
    std::string fixed;
    {
        std::string esc_cmd;
        for (char c : cmd) {
            esc_cmd += c == '\\' ? std::string("\\\\") : std::string(1, c);
        }
        size_t pos = 0;
        fixed = json;
        while ((pos = fixed.find(cmd, pos)) != std::string::npos) {
            fixed.replace(pos, cmd.size(), esc_cmd);
            pos += esc_cmd.size();
        }
    }
    const Recipe recipe = parse_recipe(fixed);
    CHECK(recipe.steps.size() == 3);
    CHECK(recipe.steps[1].copy_to_dir == "maps\\x");
    CHECK(recipe.required.size() == 4);

    write(root / "install" / "terrain" / "bake.r32", "x");  // a bake prefix counts by its .r32
    RunOptions opt;
    opt.install_dir = root / "install";
    opt.state_dir = root / "state";
    opt.placeholders.bf2 = "C:\\BF2 here";
    std::vector<std::string> seen;
    opt.on_event = [&](const StepEvent& ev) {
        if (ev.kind != StepEvent::started) {
            seen.push_back(ev.step->label + (ev.kind == StepEvent::finished ? "+" : ev.kind == StepEvent::skipped ? "=" : "!"));
        }
    };
    RunResult r = run_recipe(recipe, opt);
    CHECK(r.ran == 2);
    CHECK(r.failed.size() == 1);
    CHECK(r.missing == std::vector<std::string>{"nothing.txt"});
    CHECK((seen == std::vector<std::string>{"one+", "two+", "three!"}));
    std::ifstream out1(root / "install" / "out1.txt");
    std::string line;
    std::getline(out1, line);
    out1.close();
    CHECK(line == "C:\\BF2 here");
    CHECK(fs::exists(root / "install" / "maps" / "x" / "two.ini"));
    CHECK(!fs::exists(root / "state" / "scratch"));
    CHECK(done_steps(root / "state") == std::set<std::string>({"k1", "k2"}));

    // Again: the done steps are skipped, the failed one tried again.
    seen.clear();
    r = run_recipe(recipe, opt);
    CHECK(r.ran == 0 && r.skipped == 2 && r.failed.size() == 1);
    CHECK((seen == std::vector<std::string>{"one=", "two=", "three!"}));

    // One phase only; and --force.
    seen.clear();
    opt.phases = {"bf2"};
    opt.force = true;
    r = run_recipe(recipe, opt);
    CHECK(r.ran == 2 && r.failed.empty() && r.missing.empty());
    fs::remove_all(root);
}

// A step changed in one recipe and changed back in a later one runs again: its
// old key mustn't still count as done (bug reports 77, 81, 82, where six
// planets' bakes came back to their first install's argv and were skipped).
void test_changed_back_step_runs_again() {
    const fs::path root = fs::temp_directory_path() / "swbfo_extract_changed_back_test";
    fs::remove_all(root);
    wchar_t system[MAX_PATH] = {};
    GetSystemDirectoryW(system, MAX_PATH);
    const std::string cmd = path_utf8(fs::path(system) / "cmd.exe");
    auto step = [&](const std::string& label, const std::string& key, const std::string& shell) {
        RecipeStep s;
        s.phase = "swg";
        s.label = label;
        s.key = key;
        s.argv = {cmd, "/c", shell};
        return s;
    };
    // Each step appends its name to runs.txt, so the file says what ran.
    auto recipe = [&](const std::string& bake_key, const std::string& bake_shell, bool with_bake = true) {
        Recipe r;
        r.format = 1;
        if (with_bake) {
            r.steps.push_back(step("bake", bake_key, bake_shell));
        }
        r.steps.push_back(step("people", "kP", "echo P>> runs.txt"));
        return r;
    };
    const Recipe a = recipe("kA", "echo A>> runs.txt");
    const Recipe b = recipe("kB", "echo B>> runs.txt");
    const Recipe b_fails = recipe("kB", "exit 1");
    const Recipe no_bake = recipe("", "", false);
    RunOptions opt;
    opt.install_dir = root / "install";
    opt.state_dir = root / "state";
    fs::create_directories(opt.install_dir);
    auto runs = [&] {
        std::vector<std::string> out;
        std::ifstream in(opt.install_dir / "runs.txt");
        for (std::string line; std::getline(in, line);) {
            while (!line.empty() && (line.back() == ' ' || line.back() == '\r')) {
                line.pop_back();
            }
            out.push_back(line);
        }
        return out;
    };

    // A, then B: only the changed bake runs, and A's key is forgotten.
    RunResult r = run_recipe(a, opt);
    CHECK(r.ok() && r.ran == 2);
    r = run_recipe(b, opt);
    CHECK(r.ok() && r.ran == 1 && r.skipped == 1);
    CHECK(done_steps(opt.state_dir) == std::set<std::string>({"kB", "kP"}));
    CHECK(!fs::exists(opt.state_dir / "extracted.txt.new"));
    // Back to A: the bake runs again, so the install has A's output, not B's.
    r = run_recipe(a, opt);
    CHECK(r.ok() && r.ran == 1 && r.skipped == 1);
    CHECK((runs() == std::vector<std::string>{"A", "P", "B", "A"}));
    CHECK(done_steps(opt.state_dir) == std::set<std::string>({"kA", "kP"}));

    // B's bake fails partway: back to A, the bake runs again (its output may
    // be half-written), the people step stays done.
    r = run_recipe(b_fails, opt);
    CHECK(r.failed.size() == 1 && r.skipped == 1);
    CHECK(done_steps(opt.state_dir) == std::set<std::string>({"kP"}));
    r = run_recipe(a, opt);
    CHECK(r.ok() && r.ran == 1);
    CHECK((runs() == std::vector<std::string>{"A", "P", "B", "A", "A"}));

    // A version without the bake, where nothing needed running (the launcher
    // prunes on start), then A again: the bake runs again.
    CHECK(prune_done(opt.state_dir, no_bake) == std::set<std::string>({"kP"}));
    r = run_recipe(a, opt);
    CHECK(r.ok() && r.ran == 1 && r.skipped == 1);
    CHECK((runs() == std::vector<std::string>{"A", "P", "B", "A", "A", "A"}));

    // Recorded twice (a forced run) or not at all: duplicates go, nothing breaks.
    mark_done(opt.state_dir, "kA");
    CHECK(prune_done(opt.state_dir, a) == std::set<std::string>({"kA", "kP"}));
    CHECK(prune_done(root / "nothing", a).empty());
    CHECK(!fs::exists(root / "nothing"));
    std::ifstream list(opt.state_dir / "extracted.txt");
    CHECK(std::distance(std::istreambuf_iterator<char>(list), std::istreambuf_iterator<char>()) == 6);
    list.close();
    fs::remove_all(root);
}

// A step whose key changed only in how keys are worked out lists its old key
// (also_done_as): done under that, it doesn't run again, and is recorded under
// its new key; done under neither, it runs.
void test_also_done_as() {
    const fs::path root = fs::temp_directory_path() / "swbfo_extract_also_done_test";
    fs::remove_all(root);
    wchar_t system[MAX_PATH] = {};
    GetSystemDirectoryW(system, MAX_PATH);
    std::string cmd;
    for (const char c : path_utf8(fs::path(system) / "cmd.exe")) {
        cmd += c == '\\' ? std::string("\\\\") : std::string(1, c);
    }
    const Recipe old_keys = parse_recipe(R"({"format": 1, "steps": [
      {"phase": "swg", "label": "city", "key": "kOld", "argv": [")" + cmd + R"(", "/c", "echo city>> runs.txt"]},
      {"phase": "swg", "label": "flora", "key": "kF", "argv": [")" + cmd + R"(", "/c", "echo flora>> runs.txt"]}
    ]})");
    const Recipe new_keys = parse_recipe(R"({"format": 1, "steps": [
      {"phase": "swg", "label": "city", "key": "kNew", "also_done_as": ["kOld"],
       "argv": [")" + cmd + R"(", "/c", "echo city>> runs.txt"]},
      {"phase": "swg", "label": "flora", "key": "kF2", "also_done_as": ["kGone"],
       "argv": [")" + cmd + R"(", "/c", "echo flora>> runs.txt"]}
    ]})");
    const Recipe later = parse_recipe(R"({"format": 1, "steps": [
      {"phase": "swg", "label": "city", "key": "kNew", "argv": [")" + cmd + R"(", "/c", "echo city>> runs.txt"]},
      {"phase": "swg", "label": "flora", "key": "kF2", "argv": [")" + cmd + R"(", "/c", "echo flora>> runs.txt"]}
    ]})");
    CHECK(old_keys.steps[0].also_done_as.empty());
    CHECK(new_keys.steps[0].also_done_as == std::vector<std::string>{"kOld"});
    RunOptions opt;
    opt.install_dir = root / "install";
    opt.state_dir = root / "state";
    fs::create_directories(opt.install_dir);
    auto runs = [&] {
        std::vector<std::string> out;
        std::ifstream in(opt.install_dir / "runs.txt");
        for (std::string line; std::getline(in, line);) {
            while (!line.empty() && (line.back() == ' ' || line.back() == '\r')) {
                line.pop_back();
            }
            out.push_back(line);
        }
        return out;
    };
    RunResult r = run_recipe(old_keys, opt);
    CHECK(r.ok() && r.ran == 2);
    // The launcher's check before it extracts (prune_done) already counts it
    // done, and records the new key.
    CHECK(prune_done(opt.state_dir, new_keys) == std::set<std::string>({"kOld", "kNew"}));
    CHECK(done_steps(opt.state_dir) == std::set<std::string>({"kOld", "kNew"}));
    r = run_recipe(new_keys, opt);
    CHECK(r.ok() && r.ran == 1 && r.skipped == 1);
    CHECK((runs() == std::vector<std::string>{"city", "flora", "flora"}));
    CHECK(done_steps(opt.state_dir) == std::set<std::string>({"kOld", "kNew", "kF2"}));
    // A later recipe without the old keys: they're forgotten, nothing runs.
    r = run_recipe(later, opt);
    CHECK(r.ok() && r.ran == 0 && r.skipped == 2);
    CHECK(done_steps(opt.state_dir) == std::set<std::string>({"kNew", "kF2"}));
    // Back to the old keys (an older release again): both run.
    r = run_recipe(old_keys, opt);
    CHECK(r.ok() && r.ran == 2);
    fs::remove_all(root);
}

void test_placeholders() {
    Placeholders p;
    p.tools = "C:\\t";
    p.swg = "D:\\s.sources";
    CHECK(expand("{tools}\\swgtool.exe", p) == "C:\\t\\swgtool.exe");
    CHECK(expand("{swg}|{swg}|{other}", p) == "D:\\s.sources|D:\\s.sources|{other}");
}

void test_classify_folders() {
    const fs::path root = fs::temp_directory_path() / "swbfo_classify_test";
    fs::remove_all(root);
    // Battlefront II's game folder (GameData\Data\_lvl_pc is found from it).
    write(root / "Star Wars Battlefront II Classic" / "GameData" / "Data" / "_lvl_pc" / "ingame.lvl", "x");
    write(root / "Star Wars Battlefront II Classic" / "GameData" / "Data" / "_lvl_pc" / "mission.lvl", "x");
    // The Classic Collection.
    write(root / "STAR WARS Battlefront Classic Collection" / "_lvl_pc" / "ingame.lvl", "x");
    write(root / "STAR WARS Battlefront Classic Collection" / "_lvl_pc" / "mission.lvl", "x");
    // An emulator's client: SOE archives, its own, and a non-archive .tre.
    write(root / "SWGEmu" / "bottom.tre", std::string("EERT5000") + std::string(40, '\0'));
    write(root / "SWGEmu" / "custom.tre", std::string("EERT5000") + std::string(40, '\0'));
    write(root / "SWGEmu" / "junk.tre", "hello");
    // Restoration's.
    write(root / "SWG Restoration" / "SwgRestoration_00.tre", std::string("EERT6000") + std::string(40, '\0'));
    // Disc cabinets.
    write(root / "disc" / "data1.hdr", "x");
    write(root / "disc" / "data1.cab", "x");

    auto one = [&](const char* dir) { return classify_folder(root / dir); };
    auto bf2 = one("Star Wars Battlefront II Classic");
    CHECK(bf2.size() == 1 && bf2[0].kind == SourceKind::bf2);
    CHECK(!bf2.empty() && bf2[0].path.filename() == "_lvl_pc");
    auto cc = one("STAR WARS Battlefront Classic Collection");
    CHECK(cc.size() == 1 && cc[0].kind == SourceKind::bf2_unsupported);
    auto emu = one("SWGEmu");
    CHECK(emu.size() == 1 && emu[0].kind == SourceKind::swg_archives && emu[0].archives == 2);
    auto res = one("SWG Restoration");
    CHECK(res.size() == 1 && res[0].kind == SourceKind::swg_encrypted);
    auto disc = one("disc");
    CHECK(disc.size() == 1 && disc[0].kind == SourceKind::swg_cabs);
    // The parent folder finds its children's (one level down).
    CHECK(classify_folder(root).size() == 5);
    CHECK(classify_folder(root / "nope").empty());

    write_sources_file(root / "x.sources", "C:\\m.tsv", {root / "SWGEmu", root / "disc"});
    std::ifstream in(root / "x.sources");
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    CHECK(text.find("manifest C:\\m.tsv\n") != std::string::npos);
    CHECK(text.find("source " + path_utf8(root / "SWGEmu") + "\n") != std::string::npos);
    fs::remove_all(root);
}

} // namespace

int main() {
    try {
        test_command_line_round_trips();
        test_placeholders();
        test_recipe_runs_and_resumes();
        test_changed_back_step_runs_again();
        test_also_done_as();
        test_classify_folders();
    } catch (const std::exception& e) {
        std::printf("FAIL: exception: %s\n", e.what());
        ++failures;
    }
    if (failures == 0) {
        std::printf("extract_test: all passed\n");
    }
    return failures == 0 ? 0 : 1;
}
