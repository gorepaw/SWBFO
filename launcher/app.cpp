#include "app.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <sstream>

#include <imgui.h>
#include <nlohmann/json.hpp>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>

#include "extract/cabs.h"
#include "extract/iso.h"
#include "extract/process.h"
#include "extract/recipe.h"
#include "release_key.h"
#include "theme.h"

namespace fs = std::filesystem;
using namespace swbfo::extract;

namespace swbfo::launcher {

namespace {

constexpr const char* manifest_name = "swg-total-experience-2005.tsv";

std::string trim(std::string s) {
    const auto not_space = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
    s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
    return s;
}

std::string read_text(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

// Opens a web page in the player's browser: http(s) only.
void open_url(const std::string& url) {
    if (url.rfind("https://", 0) == 0 || url.rfind("http://", 0) == 0) {
        ShellExecuteW(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

// One news block's text, wrapped to the space left on the line: bold runs in
// full white, links in hologram blue (they open in the browser), the rest dim.
// Draws nothing outside the window's visible part.
void news_text(const NewsBlock& block, float indent) {
    const float s = theme::scale();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float left = start.x + indent;
    const float right = start.x + ImGui::GetContentRegionAvail().x;
    const float line = ImGui::GetTextLineHeight() + 2 * s;
    const float space = ImGui::CalcTextSize(" ").x;
    const float clip_top = draw->GetClipRectMin().y, clip_bottom = draw->GetClipRectMax().y;
    const bool hovered_window = ImGui::IsWindowHovered();
    ImVec2 pos(left, start.y);
    bool first = true;
    bool spaced = false;  // carried across runs: a run may end in the space before the next
    for (const auto& run : block.runs) {
        bool joined = false;  // a word of this run already drawn
        const ImVec4 color = !run.href.empty() ? theme::holo
                             : run.strong || block.kind == NewsBlock::heading ? theme::text
                                                                               : theme::dim;
        size_t i = 0;
        while (i < run.text.size()) {
            while (i < run.text.size() && run.text[i] == ' ') {
                spaced = true;
                ++i;
            }
            size_t end = i;
            while (end < run.text.size() && run.text[end] != ' ') {
                ++end;
            }
            if (end == i) {
                break;
            }
            const char* word = run.text.data() + i;
            const char* word_end = run.text.data() + end;
            const ImVec2 size = ImGui::CalcTextSize(word, word_end);
            float gap = spaced && !first ? space : 0;
            if (!first && pos.x + gap + size.x > right) {
                pos = ImVec2(left, pos.y + line);
                gap = 0;
            }
            pos.x += gap;
            const bool visible = pos.y + line >= clip_top && pos.y <= clip_bottom;
            if (visible) {
                draw->AddText(pos, ImGui::GetColorU32(color), word, word_end);
                if (!run.href.empty()) {
                    const ImVec2 to(pos.x + size.x, pos.y + size.y);
                    // The space before a word joins its link when the word before is in the same link.
                    const float from = pos.x - (gap > 0 && joined ? gap : 0);
                    const bool hover = hovered_window && ImGui::IsMouseHoveringRect(ImVec2(from, pos.y), to);
                    const ImVec4 under = hover ? theme::gold_hot : theme::holo;
                    draw->AddLine(ImVec2(from, to.y), to,
                                  ImGui::GetColorU32(ImVec4(under.x, under.y, under.z, hover ? 1.0f : 0.4f)), 1.0f * s);
                    if (hover) {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        ImGui::SetTooltip("%s", run.href.c_str());
                        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                            open_url(run.href);
                        }
                    }
                }
            }
            pos.x += size.x;
            first = false;
            spaced = false;
            joined = true;
            i = end;
        }
    }
    ImGui::Dummy(ImVec2(right - start.x, pos.y + line - start.y));
}

std::string megabytes(uint64_t bytes) {
    return std::format("{:.0f} MB", double(bytes) / (1024.0 * 1024.0));
}

std::optional<fs::path> pick_folder(const wchar_t* title) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        return std::nullopt;
    }
    DWORD opts = 0;
    dialog->GetOptions(&opts);
    dialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dialog->SetTitle(title);
    std::optional<fs::path> out;
    if (SUCCEEDED(dialog->Show(GetActiveWindow()))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                out = fs::path(path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dialog->Release();
    return out;
}

void wrapped(const std::string& text) {
    ImGui::TextWrapped("%s", text.c_str());
}

// Without a \\?\ prefix: CreateProcess and the shell are stricter about
// paths than std::filesystem.
std::wstring plain(const fs::path& p) {
    std::wstring w = p.wstring();
    if (w.starts_with(LR"(\\?\)") && !w.starts_with(LR"(\\?\UNC\)")) {
        w.erase(0, 4);
    }
    return w;
}

// A path as one command-line argument, quoted (a trailing backslash doubled,
// or it would escape the closing quote).
std::wstring quoted(const fs::path& p) {
    std::wstring w = plain(p);
    if (!w.empty() && w.back() == L'\\') {
        w += L'\\';
    }
    return L"\"" + w + L"\"";
}

// Starts `exe` with `args`, not waiting. Returns a Windows error, or 0.
DWORD start_detached(const fs::path& exe, const std::wstring& args, const fs::path& cwd) {
    const std::wstring path = plain(exe), dir = plain(cwd);
    std::wstring cmd = L"\"" + path + L"\"" + (args.empty() ? L"" : L" " + args);
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(path.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        dir.empty() ? nullptr : dir.c_str(), &si, &pi)) {
        return GetLastError();
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}

std::string lower_ascii(std::string s) {
    for (auto& c : s) {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string gigabytes(uint64_t bytes) {
    return std::format("{:.1f} GB", double(bytes) / 1e9);
}

// Room the game needs on a new drive: the game files and what extraction makes.
constexpr uint64_t install_room = uint64_t(6) << 30;

} // namespace

Config load_config(const fs::path& file) {
    return parse_config(read_text(file));
}

Config parse_config(const std::string& text) {
    Config c;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#' || line.find('=') == std::string::npos) {
            continue;
        }
        const std::string key = trim(line.substr(0, line.find('=')));
        const std::string value = trim(line.substr(line.find('=') + 1));
        if (key == "channel") {
            c.channel = value;
        } else if (key == "api") {
            c.api = value;
            while (!c.api.empty() && c.api.back() == '/') {
                c.api.pop_back();
            }
        } else if (key == "server") {
            c.server = value;
        } else if (key == "site") {
            c.site = value;
            while (!c.site.empty() && c.site.back() == '/') {
                c.site.pop_back();
            }
        } else if (key == "url") {
            c.url = value;
            while (!c.url.empty() && c.url.back() == '/') {
                c.url.pop_back();
            }
        }
    }
    return c;
}

// Paths inside the install (the discs' archives in state/swg_discs) are kept
// relative to it, so the whole folder can be moved.
std::string stored_path(const fs::path& install_dir, const fs::path& p) {
    const fs::path rel = p.lexically_relative(install_dir);
    const bool inside = !rel.empty() && rel.native()[0] != L'.' && !rel.is_absolute();
    return path_utf8(inside ? rel : p);
}

fs::path loaded_path(const fs::path& install_dir, const std::string& text) {
    const fs::path p = utf8_path(text);
    return p.is_absolute() ? p : install_dir / p;
}

std::optional<Setup> load_setup(const fs::path& install_dir) {
    const fs::path file = install_dir / "state" / "setup.json";
    if (!fs::exists(file)) {
        return std::nullopt;
    }
    try {
        const auto j = nlohmann::json::parse(read_text(file));
        Setup s;
        s.bf2 = loaded_path(install_dir, j.at("bf2").get<std::string>());
        for (const auto& p : j.at("swg")) {
            s.swg.push_back(loaded_path(install_dir, p.get<std::string>()));
        }
        return s;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

void save_setup(const fs::path& install_dir, const Setup& setup) {
    nlohmann::json j;
    j["bf2"] = stored_path(install_dir, setup.bf2);
    j["swg"] = nlohmann::json::array();
    for (const auto& p : setup.swg) {
        j["swg"].push_back(stored_path(install_dir, p));
    }
    fs::create_directories(install_dir / "state");
    std::ofstream(install_dir / "state" / "setup.json", std::ios::binary) << j.dump(1) << "\n";
}

App::App(fs::path launcher_exe) : exe_(std::move(launcher_exe)), dir_(exe_.parent_path()) {}

App::~App() {
    cancel_ = true;
    if (worker_.joinable()) {
        worker_.join();
    }
}

void App::run_async(std::function<void()> work) {
    if (busy_ || preview_) {
        return;
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    cancel_ = false;
    busy_ = true;
    worker_ = std::thread([this, work = std::move(work)] {
        try {
            work();
        } catch (const std::exception& e) {
            std::lock_guard lock(mutex_);
            error_ = e.what();
            screen_ = Screen::failed;
        }
        busy_ = false;
    });
}

void App::start(const std::vector<std::wstring>& args) {
    const auto has = [&](const wchar_t* name) { return std::find(args.begin(), args.end(), name) != args.end(); };
    std::optional<fs::path> cleanup;
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == L"--cleanup") {
            cleanup = fs::path(args[i + 1]);
        }
    }
    std::error_code ec;
    fs::remove(dir_ / "launcher.old.exe", ec);
    portable_ = fs::exists(dir_ / "portable.flag", ec);
    overlay_ = read_overlay(exe_);
    const bool has_cfg = fs::exists(dir_ / "launcher.cfg", ec);
    config_ = !has_cfg && overlay_ ? parse_config(overlay_->cfg) : load_config(dir_ / "launcher.cfg");
    token_ = trim(read_text(dir_ / "portable.token"));
    signed_in_ = load_sign_in(dir_);

    if (!portable_ && has(L"--uninstall")) {
        assets_bytes_ = folder_bytes(dir_ / "game" / "imported_assets");
        screen_ = Screen::uninstall;
        return;
    }
    // Not installed yet: SWBFO-Setup.exe, or a folder set up the old way
    // (the bootstrap zip). The portable build stays in its own folder, and a
    // bare launcher.exe (a developer's build) runs where it is.
    if (!portable_ && (overlay_ || has_cfg)) {
        const auto registered = registered_install();
        if (!registered || !same_folder(*registered, dir_)) {
            if (registered && fs::exists(*registered / "launcher.exe", ec)) {
                registered_ = registered;
                if (!has_cfg) {
                    // Setup run again: the game is installed, so open it.
                    if (start_detached(*registered / "launcher.exe", L"", *registered) == 0) {
                        quit_ = true;
                        return;
                    }
                }
            }
            moving_ = has_cfg;
            set_install_target(default_install_dir());
            screen_ = Screen::install;
            return;
        }
    }
    run_async([this, cleanup] {
        if (cleanup) {
            clean_old(*cleanup);
        }
        run_launcher();
    });
}

void App::run_launcher() {
    if (!config_.url.empty()) {
        do_update();
    } else {
        route();
    }
}

void App::set_install_target(const fs::path& dir) {
    std::error_code ec;
    install_to_ = dir;
    target_busy_ = !same_folder(dir, dir_) && moving_ && holds_install(dir);
    // Free space on the nearest folder that exists.
    fs::path probe = dir;
    while (!probe.empty() && !fs::exists(probe, ec) && probe.has_relative_path()) {
        probe = probe.parent_path();
    }
    const fs::space_info space = fs::space(probe, ec);
    target_free_ = ec ? std::nullopt : std::optional<uint64_t>(space.available);
    same_drive_ = lower_ascii(path_utf8(fs::absolute(dir, ec).root_name())) ==
                  lower_ascii(path_utf8(fs::absolute(dir_, ec).root_name()));
}

void App::choose_install_folder() {
    if (const auto folder = pick_folder(L"Choose where to install SWBFO")) {
        std::lock_guard lock(mutex_);
        error_.clear();
        set_install_target(install_target(*folder));
    }
}

void App::do_install() {
    fs::path to;
    bool desktop = true;
    {
        std::lock_guard lock(mutex_);
        to = install_to_;
        desktop = desktop_shortcut_;
        error_.clear();
        status_ = moving_ ? "Moving the game..." : "Installing...";
    }
    screen_ = Screen::installing;
    done_ = 0;
    total_ = 0;
    const auto fail = [&](const std::string& why) {
        std::lock_guard lock(mutex_);
        error_ = why;
        screen_ = Screen::install;
    };
    std::error_code ec;
    fs::create_directories(to, ec);
    if (ec) {
        fail("Couldn't make " + path_utf8(to) + " (" + ec.message() + "). Choose another folder.");
        return;
    }
    // The launcher and the shortcuts first: if the folder can't be written,
    // nothing has moved yet.
    if (const std::string err = copy_launcher(exe_, to / "launcher.exe"); !err.empty()) {
        fail("Couldn't install to " + path_utf8(to) + ": " + err + ". Choose another folder.");
        return;
    }
    try {
        register_install(to, desktop, install_bytes(to));
    } catch (const std::exception& e) {
        fail(std::string("Couldn't finish installing: ") + e.what());
        return;
    }
    if (moving_) {
        const std::string err = move_install(dir_, to, [this](uint64_t done, uint64_t total, const std::string& name) {
            done_ = done >> 20;
            total_ = total >> 20;
            std::lock_guard lock(mutex_);
            status_ = "Copying to the new drive: " + name;
        });
        if (!err.empty()) {
            unregister_install(to);
            fs::remove(to / "launcher.exe", ec);
            fs::remove(to, ec);  // if empty
            fail("Couldn't move the game to " + path_utf8(to) + ": " + err + ".");
            return;
        }
        update_registration(to, {}, install_bytes(to));
    } else if (overlay_) {
        std::ofstream out(to / "launcher.cfg", std::ios::binary | std::ios::trunc);
        out << overlay_->cfg;
    }
    const std::wstring args = moving_ ? L"--cleanup " + quoted(dir_) : L"";
    if (const DWORD err = start_detached(to / "launcher.exe", args, to); err != 0) {
        std::lock_guard lock(mutex_);
        error_ = std::format("Installed, but couldn't start {} (error {}). Start SWBFO from the desktop or the Start "
                             "menu.", path_utf8(to / "launcher.exe"), err);
        screen_ = Screen::failed;
        return;
    }
    quit_ = true;
}

void App::keep_here() {
    {
        std::lock_guard lock(mutex_);
        error_.clear();
        status_ = "Adding the shortcuts...";
    }
    screen_ = Screen::updating;
    register_install(dir_, desktop_shortcut_, install_bytes(dir_));
    run_launcher();
}

// After a move: the old folder's launcher (copied, as it was running), and
// the folder itself once that leaves it empty.
void App::clean_old(const fs::path& old_dir) {
    std::error_code ec;
    if (same_folder(old_dir, dir_) || holds_install(old_dir)) {
        return;
    }
    for (int attempt = 0; attempt < 20; ++attempt) {
        fs::remove(old_dir / "launcher.old.exe", ec);
        fs::remove(old_dir / "launcher.exe", ec);
        if (!fs::exists(old_dir / "launcher.exe", ec)) {
            break;
        }
        Sleep(250);  // it's still exiting
    }
    fs::remove(old_dir, ec);  // only if empty
}

// The uninstaller can't delete the exe it runs from: a copy in %TEMP% does
// the removing once this one has exited (main.cpp, --remove-install).
void App::do_uninstall() {
    wchar_t temp[MAX_PATH + 1] = {};
    GetTempPathW(DWORD(std::size(temp)), temp);
    const fs::path helper = fs::path(temp) / std::format(L"swbfo-uninstall-{}.exe", GetCurrentProcessId());
    std::lock_guard lock(mutex_);
    if (const std::string err = copy_launcher(exe_, helper); !err.empty()) {
        error_ = "Couldn't start uninstalling: " + err;
        return;
    }
    std::wstring args = L"--remove-install " + quoted(dir_) + L" --after " + std::to_wstring(GetCurrentProcessId());
    if (keep_assets_) {
        args += L" --keep-assets";
    }
    if (const DWORD err = start_detached(helper, args, fs::path(temp)); err != 0) {
        error_ = std::format("Couldn't start uninstalling (error {}).", err);
        return;
    }
    quit_ = true;
}

bool App::game_installed() const {
    std::error_code ec;
    return fs::exists(dir_ / "game" / "SWBFO.exe", ec) && fs::exists(dir_ / "game" / "project.godot", ec);
}

void App::do_update() {
    screen_ = Screen::updating;
    {
        std::lock_guard lock(mutex_);
        status_ = "Checking for updates...";
    }
    const Remote remote{config_.url, config_.channel, token_};
    FetchedManifest fetched;
    try {
        fetched = fetch_manifest(remote, release_public_key);
    } catch (const std::exception& e) {
        if (game_installed()) {
            std::lock_guard lock(mutex_);
            notice_ = std::string("Couldn't check for updates: ") + e.what();
        } else {
            throw std::runtime_error(std::string("Couldn't download the game: ") + e.what());
        }
        route();
        return;
    }
    {
        std::lock_guard lock(mutex_);
        version_ = fetched.manifest.version;
    }
    update_registration(dir_, fetched.manifest.version);
    const auto installed = installed_manifest(dir_);
    const UpdatePlan plan = plan_update(fetched.manifest, installed, dir_, "launcher.exe");
    if (fetched.manifest.min_launcher > launcher_build && !plan.replaces_launcher) {
        throw std::runtime_error("This update needs a newer launcher. Download it again from the project's page.");
    }
    if (!plan.empty()) {
        update_bytes_ = plan.bytes;
        {
            std::lock_guard lock(mutex_);
            status_ = std::format("Downloading version {}: {} files, {}", fetched.manifest.version,
                                  plan.download.size(), megabytes(plan.bytes));
        }
        const std::string err = apply_update(remote, plan, fetched.json, dir_, exe_, update_progress_, &cancel_);
        if (!err.empty()) {
            throw std::runtime_error("The update didn't finish: " + err + ". Start the launcher again to resume.");
        }
        update_registration(dir_, {}, install_bytes(dir_));
        if (plan.replaces_launcher) {
            // The new launcher carries on.
            STARTUPINFOW si{sizeof(si)};
            PROCESS_INFORMATION pi{};
            std::wstring cmd = L"\"" + exe_.wstring() + L"\" --updated";
            if (CreateProcessW(exe_.wstring().c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                               dir_.wstring().c_str(), &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                quit_ = true;
                return;
            }
        }
    } else if (!installed || installed->version != fetched.manifest.version) {
        std::ofstream(dir_ / "state" / "installed.json", std::ios::binary) << fetched.json;
    }
    route();
}

bool App::extraction_pending() const {
    const fs::path recipe_file = dir_ / "tools" / "recipe.json";
    if (!fs::exists(recipe_file)) {
        return false;
    }
    const Recipe recipe = load_recipe(recipe_file);
    // Pruned on every start, even when nothing is pending, so a step dropped
    // or changed in this version runs again if a later one brings it back.
    const std::set<std::string> done = prune_done(dir_ / "state", recipe);
    return std::any_of(recipe.steps.begin(), recipe.steps.end(),
                       [&](const RecipeStep& s) { return !done.contains(s.key); });
}

void App::route() {
    if (!game_installed()) {
        throw std::runtime_error("The game's files are missing from " + path_utf8(dir_ / "game") +
                                 ". Start the launcher again to download them.");
    }
    if (portable_) {
        screen_ = Screen::ready;
        return;
    }
    const auto setup = load_setup(dir_);
    if (!setup) {
        screen_ = Screen::welcome;
        return;
    }
    if (extraction_pending()) {
        do_extract(*setup);
        return;
    }
    screen_ = Screen::ready;
}

void App::do_search(bool full) {
    screen_ = Screen::searching;
    done_ = 0;
    SearchOptions opt;
    opt.full = full;
    opt.cancel = &cancel_;
    opt.on_progress = [this](const fs::path& dir, size_t n) {
        done_ = n;
        std::lock_guard lock(mutex_);
        status_ = path_utf8(dir);
    };
    const auto found = find_sources(opt);
    std::lock_guard lock(mutex_);
    for (const auto& s : found) {
        const bool known = std::any_of(candidates_.begin(), candidates_.end(), [&](const Candidate& c) {
            return c.source.kind == s.kind && c.source.path == s.path;
        });
        if (!known) {
            candidates_.push_back({s, false});
        }
    }
    // Choose sensibly: the first Battlefront II, every usable Galaxies source.
    bool have_bf2 = std::any_of(candidates_.begin(), candidates_.end(),
                                [](const Candidate& c) { return c.chosen && c.source.kind == SourceKind::bf2; });
    for (auto& c : candidates_) {
        if (c.source.kind == SourceKind::bf2 && !have_bf2) {
            c.chosen = have_bf2 = true;
        } else if (c.source.kind == SourceKind::swg_archives || c.source.kind == SourceKind::swg_cabs ||
                   c.source.kind == SourceKind::swg_iso) {
            c.chosen = true;
        }
    }
    searched_full_ = searched_full_ || full;
    screen_ = Screen::sources;
}

void App::add_folder() {
    const auto folder = pick_folder(L"Choose a Battlefront II or Galaxies folder");
    if (!folder) {
        return;
    }
    const auto found = classify_folder(*folder);
    std::lock_guard lock(mutex_);
    if (found.empty()) {
        error_ = "Nothing usable in " + path_utf8(*folder) + ": choose Battlefront II's game folder, a folder of "
                 "Galaxies .tre archives, or a Total Experience disc.";
        return;
    }
    error_.clear();
    for (const auto& s : found) {
        candidates_.push_back({s, s.kind == SourceKind::swg_archives || s.kind == SourceKind::swg_cabs ||
                                    s.kind == SourceKind::swg_iso});
        if (s.kind == SourceKind::bf2) {
            for (auto& c : candidates_) {
                c.chosen = c.source.kind == SourceKind::bf2 ? c.source.path == s.path : c.chosen;
            }
        }
    }
}

void App::do_verify() {
    screen_ = Screen::verifying;
    std::vector<Candidate> chosen;
    {
        std::lock_guard lock(mutex_);
        for (const auto& c : candidates_) {
            if (c.chosen) {
                chosen.push_back(c);
            }
        }
        coverage_.clear();
        base_complete_ = false;
        log_.clear();
    }
    check_free_space(chosen);
    Setup setup;
    int disc = 0;
    for (const auto& c : chosen) {
        if (c.source.kind == SourceKind::bf2) {
            setup.bf2 = c.source.path;
        } else if (c.source.kind == SourceKind::swg_archives) {
            setup.swg.push_back(c.source.path);
        } else if (c.source.kind == SourceKind::swg_cabs || c.source.kind == SourceKind::swg_iso) {
            // The discs' archives are copied out once and kept: later updates
            // read them again for new assets.
            const fs::path out = dir_ / "state" / "swg_discs" / std::to_string(disc++);
            fs::path cabs = c.source.path;
            if (c.source.kind == SourceKind::swg_iso) {
                // Disc images: their cabinets go into one folder first (2.6 GB
                // for the Total Experience), deleted once read.
                cabs = out.string() + ".cabs";
                const std::string copied = gather_iso_cabs(
                    find_iso_cabs(c.source.path), cabs,
                    [this](uint64_t done, uint64_t total, const std::string& name) {
                        done_ = done >> 20;
                        total_ = total >> 20;
                        std::lock_guard lock(mutex_);
                        status_ = "Copying from the disc images: " + name;
                    },
                    &cancel_);
                if (!copied.empty()) {
                    throw std::runtime_error("Couldn't read the disc images in " + path_utf8(c.source.path) + ": " +
                                             copied);
                }
            }
            const std::string err = extract_cab_group(
                cabs, out,
                [this](size_t done, size_t total, const std::string& name) {
                    done_ = done;
                    total_ = total;
                    std::lock_guard lock(mutex_);
                    status_ = "Reading the discs: " + name;
                },
                &cancel_);
            if (!err.empty()) {
                throw std::runtime_error("Couldn't read the Galaxies discs in " + path_utf8(c.source.path) + ": " +
                                         err);
            }
            setup.swg.push_back(out);
            if (c.source.kind == SourceKind::swg_iso) {
                std::error_code ec;
                fs::remove_all(cabs, ec);  // the copied cabinets: read now, not needed again
            }
        }
    }
    {
        std::lock_guard lock(mutex_);
        status_ = "Checking every Galaxies file against SOE's originals...";
    }
    total_ = 0;
    const fs::path sources = dir_ / "state" / "verify.sources";
    write_sources_file(sources, dir_ / "tools" / manifest_name, setup.swg);
    const fs::path log = dir_ / "state" / "logs" / "verify.log";
    fs::create_directories(log.parent_path());
    std::error_code ec;
    fs::remove(log, ec);
    const int code = run_process({path_utf8(dir_ / "tools" / "swgtool.exe"), "verify", path_utf8(sources), "--missing",
                                  path_utf8(dir_ / "state" / "logs" / "missing_swg_files.tsv")},
                                 dir_, log, &cancel_);
    if (code == process_cancelled) {
        screen_ = Screen::sources;
        return;
    }
    std::istringstream lines(read_text(log));
    std::string line;
    std::lock_guard lock(mutex_);
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        std::string tag, group;
        uint64_t found = 0, total = 0;
        if (words >> tag >> group >> found >> total && tag == "group") {
            coverage_.push_back({group, {found, total}});
        }
    }
    if (coverage_.empty()) {
        error_ = "Checking the Galaxies files failed: see " + path_utf8(log);
        screen_ = Screen::failed;
        return;
    }
    base_complete_ = code == 0;
    pending_ = setup;
}

namespace {

uint64_t bytes_in(const fs::path& dir) {
    uint64_t total = 0;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (it->is_regular_file(ec)) {
            total += it->file_size(ec);
        }
    }
    return total;
}

} // namespace

// Room for the whole setup, before anything is copied: the exported game
// files (about 5 GB), the Galaxies archives the discs hold (estimated at 1.3x
// their cabinets: on the generous side), and for disc images a temporary copy
// of the cabinets. Whatever is already there counts as done, so a resumed
// setup isn't refused for room it already used.
void App::check_free_space(const std::vector<Candidate>& chosen) {
    uint64_t need = uint64_t(5500) << 20;
    int disc = 0;
    std::error_code ec;
    for (const auto& c : chosen) {
        if (c.source.kind != SourceKind::swg_cabs && c.source.kind != SourceKind::swg_iso) {
            continue;
        }
        uint64_t cabs = 0;
        if (c.source.kind == SourceKind::swg_iso) {
            for (const auto& f : find_iso_cabs(c.source.path)) {
                cabs += f.file.size;
            }
        } else {
            for (const auto& entry : fs::directory_iterator(c.source.path, ec)) {
                if (entry.is_regular_file(ec)) {
                    cabs += entry.file_size(ec);
                }
            }
        }
        need += cabs * 13 / 10 + (c.source.kind == SourceKind::swg_iso ? cabs : 0);
        const fs::path out = dir_ / "state" / "swg_discs" / std::to_string(disc++);
        need -= std::min(need, bytes_in(out) + bytes_in(out.string() + ".cabs"));
    }
    need -= std::min(need, bytes_in(dir_ / "game" / "imported_assets"));
    const auto space = fs::space(dir_, ec);
    if (!ec && space.available < need) {
        throw std::runtime_error(std::format(
            "Not enough free space on {}: {:.1f} GB free, about {:.1f} GB needed for the game's files. Move the whole "
            "SWBFO folder (it's safe to move) to a drive with more room and start launcher.exe from there, or free "
            "some space, then try again.",
            path_utf8(dir_.root_name()), double(space.available) / 1e9, double(need) / 1e9));
    }
}

void App::do_extract(const Setup& setup) {
    screen_ = Screen::extracting;
    save_setup(dir_, setup);
    const Recipe recipe = load_recipe(dir_ / "tools" / "recipe.json");
    write_sources_file(dir_ / "state" / "swg.sources", dir_ / "tools" / manifest_name, setup.swg);
    RunOptions opt;
    opt.install_dir = dir_;
    opt.state_dir = dir_ / "state";
    opt.placeholders.tools = dir_ / "tools";
    opt.placeholders.bf2 = setup.bf2;
    opt.placeholders.swg = dir_ / "state" / "swg.sources";
    opt.cancel = &cancel_;
    total_ = recipe.steps.size();
    done_ = 0;
    {
        std::lock_guard lock(mutex_);
        log_.clear();
    }
    opt.on_event = [this](const StepEvent& ev) {
        std::lock_guard lock(mutex_);
        if (ev.kind == StepEvent::started) {
            status_ = ev.step->label;
            return;
        }
        done_ = ev.index + 1;
        if (ev.kind == StepEvent::finished) {
            log_.push_back(std::format("ok    {}  ({:.1f}s)", ev.step->label, ev.seconds));
        } else if (ev.kind == StepEvent::failed) {
            log_.push_back(std::format("FAILED {}  (log: {})", ev.step->label, path_utf8(ev.log)));
        }
    };
    const RunResult r = run_recipe(recipe, opt);
    std::lock_guard lock(mutex_);
    if (r.cancelled) {
        error_ = "Extraction paused. Start the launcher again (or press Continue) to pick up where it stopped.";
        screen_ = Screen::failed;
    } else if (!r.ok()) {
        std::string why;
        for (size_t i = 0; i < r.failed.size() && i < 5; ++i) {
            why += "\n  " + r.failed[i];
        }
        if (!r.missing.empty()) {
            why += std::format("\n  {} expected files weren't made (first: {})", r.missing.size(), r.missing[0]);
        }
        error_ = std::format("{} of {} extraction steps failed:{}", r.failed.size(), recipe.steps.size(), why);
        screen_ = Screen::failed;
    } else {
        screen_ = Screen::ready;
        update_registration(dir_, version_, install_bytes(dir_));
    }
}

void App::do_sign_in(std::string email, std::string password) {
    try {
        const SignedIn s = sign_in(config_.api, email, password);
        save_sign_in(dir_, s);
        std::lock_guard lock(mutex_);
        signed_in_ = s;
        account_error_.clear();
        account_status_.clear();
    } catch (const std::exception& e) {
        std::lock_guard lock(mutex_);
        account_error_ = e.what();
        account_status_.clear();
    }
}

void App::do_play_online() {
    std::optional<SignedIn> current;
    {
        std::lock_guard lock(mutex_);
        current = signed_in_;
        account_status_ = "Joining...";
    }
    try {
        if (!current) {
            throw std::runtime_error("sign in first");
        }
        // A fresh refresh token each time (the old one stops working), then a
        // join token for the server, handed to the game in a file.
        const SignedIn fresh = refresh(config_.api, current->refresh_token);
        save_sign_in(dir_, fresh);
        {
            std::lock_guard lock(mutex_);
            signed_in_ = fresh;
        }
        const Join j = join(config_.api, fresh.refresh_token, config_.server);
        const fs::path token_file = dir_ / "state" / "join_token.txt";
        {
            std::ofstream out(token_file, std::ios::binary | std::ios::trunc);
            out << j.token;
        }
        play(L"--connect " + extract::widen(j.address) + L" --token-file \"" + token_file.wstring() + L"\"");
    } catch (const std::exception& e) {
        std::lock_guard lock(mutex_);
        account_error_ = e.what();
        account_status_.clear();
        if (std::string(e.what()).find("sign in again") != std::string::npos) {
            signed_in_.reset();
            forget_sign_in(dir_);
        }
    }
}

void App::play(const std::wstring& args) {
    if (preview_) {
        return;
    }
    // CreateProcess is stricter about the working directory than std::filesystem
    // (a \\?\ prefix, an over-long path): it fails with ERROR_DIRECTORY (267)
    // though the folder is there. The release template starts in its own
    // folder whatever it's given, so plain-drive the path, and if Windows still
    // won't take it, start without one.
    std::wstring game = (dir_ / "game").wstring();
    if (game.starts_with(LR"(\\?\)") && !game.starts_with(LR"(\\?\UNC\)")) {
        game.erase(0, 4);
    }
    const std::wstring exe = game + L"\\SWBFO.exe";
    std::wstring cmd = L"\"" + exe + L"\"";
    if (!args.empty()) {
        cmd += L" -- " + args;
    }
    const auto start = [&](const wchar_t* cwd) {
        STARTUPINFOW si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, cwd, &si, &pi)) {
            return GetLastError();
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return DWORD(ERROR_SUCCESS);
    };
    DWORD err = start(game.c_str());
    if (err == ERROR_DIRECTORY) {
        err = start(nullptr);
    }
    if (err == ERROR_SUCCESS) {
        quit_ = true;
        return;
    }
    wchar_t* text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                   err, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::string why = text ? path_utf8(fs::path(text)) : std::string();
    LocalFree(text);
    while (!why.empty() && (why.back() == '\n' || why.back() == '\r' || why.back() == ' ' || why.back() == '.')) {
        why.pop_back();
    }
    std::lock_guard lock(mutex_);
    error_ = std::format("Couldn't start {} (error {}{}{})", path_utf8(fs::path(exe)), err, why.empty() ? "" : ": ",
                         why);
}

bool App::frame() {
    namespace th = theme;
    th::draw_backdrop(ImGui::GetTime());
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("##launcher", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground);
    const float s = th::scale();
    ImDrawList* draw = ImGui::GetWindowDrawList();

    // The top bar: the mark and the name; the build on the right.
    const ImVec2 top = ImGui::GetCursorScreenPos();
    th::emblem(draw, ImVec2(top.x + 18 * s, top.y + 18 * s), 17 * s);
    ImGui::SetCursorScreenPos(ImVec2(top.x + 48 * s, top.y + 1 * s));
    ImGui::PushFont(th::fonts().title);
    ImGui::TextColored(th::gold, "SWBFO");
    ImGui::PopFont();
    {
        std::string build;
        {
            std::lock_guard lock(mutex_);
            build = version_.empty() ? "" : "v" + version_ + (portable_ ? "  portable" : "");
        }
        ImGui::PushFont(th::fonts().label);
        const char* alpha = "OPEN ALPHA";
        const float right = top.x + ImGui::GetContentRegionAvail().x;
        const float aw = ImGui::CalcTextSize(alpha).x;
        draw->AddCircleFilled(ImVec2(right - aw - 14 * s, top.y + 12 * s), 3.5f * s,
                              ImGui::GetColorU32(th::good), 12);
        draw->AddText(ImVec2(right - aw, top.y + 5 * s), ImGui::GetColorU32(th::holo), alpha);
        ImGui::PopFont();
        if (!build.empty()) {
            const float bw = ImGui::CalcTextSize(build.c_str()).x;
            draw->AddText(ImVec2(right - bw, top.y + 24 * s), ImGui::GetColorU32(th::faint), build.c_str());
        }
    }
    ImGui::SetCursorScreenPos(ImVec2(top.x, top.y + 46 * s));
    ImGui::TextColored(th::dim, "A Star Wars Galaxies Private Server with the Gameplay of Battlefront II");
    ImGui::Dummy(ImVec2(0, 6 * s));

    const Screen screen = screen_.load();
    if (!news_feed_ && (screen == Screen::ready || screen == Screen::updating)) {
        start_news();
    }

    // The screen, in a panel down the middle; the horizon shows below it. The
    // ready screen is wider, for the news.
    const float avail = ImGui::GetContentRegionAvail().x;
    const float width = std::min(avail, (screen == Screen::ready ? 1140 : 940) * s);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - width) / 2);
    const float height = std::clamp(ImGui::GetContentRegionAvail().y - 110 * s, 200 * s, 600 * s);
    th::begin_panel("##screen", ImVec2(width, height));
    switch (screen) {
    case Screen::install: draw_install(); break;
    case Screen::installing: draw_installing(); break;
    case Screen::uninstall: draw_uninstall(); break;
    case Screen::updating: draw_updating(); break;
    case Screen::welcome: draw_welcome(); break;
    case Screen::searching: draw_searching(); break;
    case Screen::sources: draw_sources(); break;
    case Screen::verifying: draw_verifying(); break;
    case Screen::extracting: draw_extracting(); break;
    case Screen::ready: draw_ready(); break;
    case Screen::failed: draw_failed(); break;
    }
    th::end_panel();
    const char* fine = "An unofficial, non-commercial fan project.";
    draw->AddText(ImVec2(vp->WorkPos.x + 28 * s, vp->WorkPos.y + vp->WorkSize.y - 30 * s),
                  ImGui::GetColorU32(th::faint), fine);
    ImGui::End();
    return !quit_;
}

void App::draw_install() {
    std::lock_guard lock(mutex_);
    const float s = theme::scale();
    theme::kicker(moving_ ? "Install" : "Welcome");
    theme::heading(registered_ ? "SWBFO is already installed" : "Install SWBFO on this computer", true);
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, theme::dim);
    if (registered_) {
        wrapped("It's installed in " + path_utf8(*registered_) + ". This is another copy, in " + path_utf8(dir_) +
                ": open the installed one, or keep this copy where it is to use it instead.");
    } else if (moving_) {
        wrapped("The game is set up in " + path_utf8(dir_) + ". Installing moves it into its own folder and adds "
                "SWBFO to the Start menu, the desktop and Windows' list of installed apps. Nothing is downloaded or "
                "extracted again.");
    } else {
        wrapped("SWBFO installs for you alone (no administrator needed) and goes in the Start menu, on the desktop "
                "and in Windows' list of installed apps, where you can uninstall it. The game needs about 6 GB once "
                "the launcher has converted your Battlefront II and Galaxies files.");
    }
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, 8 * s));
    theme::field_label("Install to");
    {
        std::string where = path_utf8(install_to_);
        ImGui::PushItemWidth(-FLT_MIN);
        ImGui::InputText("##where", where.data(), where.size() + 1, ImGuiInputTextFlags_ReadOnly);
        ImGui::PopItemWidth();
    }
    const bool moving_here = moving_ && same_folder(install_to_, dir_);
    const bool room = !target_free_ || (moving_ && same_drive_) || *target_free_ >= install_room;
    if (target_busy_) {
        ImGui::TextColored(theme::red, "SWBFO is already installed there. Choose another folder.");
    } else if (moving_here) {
        ImGui::TextDisabled("That's where it is now: it stays there.");
    } else if (!room) {
        ImGui::TextColored(theme::warn, "Only %s free on %s: the game needs about %s. Choose another drive.",
                           gigabytes(*target_free_).c_str(), path_utf8(install_to_.root_name()).c_str(),
                           gigabytes(install_room).c_str());
    } else if (target_free_) {
        ImGui::TextDisabled("%s free on %s", gigabytes(*target_free_).c_str(),
                            path_utf8(install_to_.root_name()).c_str());
    }
    ImGui::Spacing();
    ImGui::Checkbox("Put a shortcut on the desktop", &desktop_shortcut_);
    if (!error_.empty()) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(theme::red, "%s", error_.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Dummy(ImVec2(0, 8 * s));
    if (theme::button("Install", true, !target_busy_ && room && !busy_)) {
        if (moving_here) {
            run_async([this] { keep_here(); });
        } else {
            run_async([this] { do_install(); });
        }
    }
    ImGui::SameLine();
    if (theme::button("Change folder...")) {
        mutex_.unlock();
        choose_install_folder();
        mutex_.lock();
    }
    if (moving_ && !moving_here) {
        ImGui::SameLine();
        if (theme::button("Keep it where it is")) {
            run_async([this] { keep_here(); });
        }
    }
    if (registered_) {
        ImGui::SameLine();
        if (theme::button("Open the installed one")) {
            if (start_detached(*registered_ / "launcher.exe", L"", *registered_) == 0) {
                quit_ = true;
            }
        }
    }
}

void App::draw_installing() {
    std::lock_guard lock(mutex_);
    theme::kicker("Install");
    theme::heading(moving_ ? "Moving the game" : "Installing", true);
    ImGui::Spacing();
    wrapped(status_);
    if (total_ > 0) {
        ImGui::Spacing();
        theme::progress(float(double(done_) / double(total_)),
                        std::format("{} of {}", megabytes(done_ << 20), megabytes(total_ << 20)).c_str());
    }
}

void App::draw_uninstall() {
    std::lock_guard lock(mutex_);
    const float s = theme::scale();
    theme::kicker("Uninstall");
    theme::heading("Remove SWBFO from this computer", true);
    ImGui::Spacing();
    wrapped("This deletes the game from " + path_utf8(dir_) + ", its shortcuts and its entry in Windows' installed "
            "apps.");
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, theme::dim);
    wrapped("Your Battlefront II and Galaxies installs aren't touched, and your account lives on swbfo.com, so "
            "nothing on it is lost.");
    ImGui::PopStyleColor();
    if (assets_bytes_ > 0) {
        ImGui::Dummy(ImVec2(0, 6 * s));
        const std::string keep = "Keep the files converted from your games (" + gigabytes(assets_bytes_) +
                                 "), so installing here again skips that step";
        ImGui::Checkbox(keep.c_str(), &keep_assets_);
    }
    if (!error_.empty()) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(theme::red, "%s", error_.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Dummy(ImVec2(0, 10 * s));
    if (theme::button("Uninstall", true)) {
        mutex_.unlock();
        do_uninstall();
        mutex_.lock();
    }
    ImGui::SameLine();
    if (theme::button("Cancel")) {
        quit_ = true;
    }
}

void App::draw_updating() {
    std::lock_guard lock(mutex_);
    theme::kicker("Updates");
    theme::heading("Keeping your game current", true);
    ImGui::Spacing();
    wrapped(status_);
    if (update_bytes_ > 0) {
        ImGui::Spacing();
        const float f = float(double(update_progress_.bytes.load()) / double(update_bytes_));
        theme::progress(std::min(f, 1.0f),
                        std::format("{} of {}", megabytes(update_progress_.bytes), megabytes(update_bytes_)).c_str());
        ImGui::Spacing();
        if (theme::button("Cancel")) {
            cancel_ = true;
        }
    }
    ImGui::Dummy(ImVec2(0, 8 * theme::scale()));
    draw_news();
}

void App::draw_welcome() {
    theme::kicker("First time here");
    theme::heading("Bring your own games", true);
    ImGui::Spacing();
    wrapped("This game is built from your own copies of Star Wars Battlefront II (2005) and Star Wars Galaxies. "
            "Nothing from either game comes with it: the launcher reads the files it needs from your installs and "
            "converts them, once (about 10 minutes and 5 GB).");
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, theme::dim);
    wrapped("May the launcher look for them? It reads folder names, the Windows registry's list of installed "
            "programs, Steam's and GOG's records, and the headers of game archives. Nothing leaves this computer.");
    ImGui::Spacing();
    wrapped("Galaxies files can come from the Total Experience discs (or their disc images), an old SOE install, or "
            "a SWGEmu or SWG Legends client folder: only files identical to SOE's originals are used. SWG "
            "Restoration's archives are encrypted and can't be used.");
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, 10 * theme::scale()));
    if (theme::button("Look in the usual places", true)) {
        run_async([this] { do_search(false); });
    }
    ImGui::SameLine();
    if (theme::button("Search every drive")) {
        run_async([this] { do_search(true); });
    }
    ImGui::SameLine();
    if (theme::button("I'll choose the folders")) {
        screen_ = Screen::sources;
    }
}

void App::draw_searching() {
    theme::kicker("Searching");
    theme::heading("Looking for Battlefront II and Galaxies", true);
    ImGui::Spacing();
    {
        std::lock_guard lock(mutex_);
        if (done_ > 0) {
            ImGui::Text("%llu folders read", static_cast<unsigned long long>(done_.load()));
            ImGui::TextDisabled("%s", status_.c_str());
        } else {
            ImGui::TextDisabled("Starting...");
        }
    }
    ImGui::Spacing();
    if (theme::button("Stop searching")) {
        cancel_ = true;
    }
}

void App::draw_sources() {
    std::lock_guard lock(mutex_);
    const auto has = [&](SourceKind k) {
        return std::any_of(candidates_.begin(), candidates_.end(),
                           [&](const Candidate& c) { return c.chosen && c.source.kind == k; });
    };
    const bool bf2 = has(SourceKind::bf2);
    const bool swg = has(SourceKind::swg_archives) || has(SourceKind::swg_cabs) || has(SourceKind::swg_iso);
    theme::kicker("Your games");
    theme::heading("Choose what to use", true);
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, theme::dim);
    wrapped(candidates_.empty() ? "Nothing found yet. Add the folders yourself, or search every drive."
                                : "Found these. Tick the ones to use: one Battlefront II, and any Galaxies sources "
                                  "(they fill each other's gaps).");
    ImGui::PopStyleColor();
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.012f, 0.024f, 0.055f, 0.7f));
    if (ImGui::BeginChild("##found", ImVec2(0, -ImGui::GetFontSize() * 5.2f), ImGuiChildFlags_Borders)) {
        for (size_t i = 0; i < candidates_.size(); ++i) {
            Candidate& c = candidates_[i];
            ImGui::PushID(int(i));
            const bool usable = c.source.kind == SourceKind::bf2 || c.source.kind == SourceKind::swg_archives ||
                                c.source.kind == SourceKind::swg_cabs || c.source.kind == SourceKind::swg_iso;
            const bool is_bf2 = c.source.kind == SourceKind::bf2 || c.source.kind == SourceKind::bf2_unsupported;
            ImGui::BeginDisabled(!usable);
            if (ImGui::Checkbox("##use", &c.chosen) && c.chosen && c.source.kind == SourceKind::bf2) {
                for (auto& other : candidates_) {
                    if (&other != &c && other.source.kind == SourceKind::bf2) {
                        other.chosen = false;
                    }
                }
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            // The small Michroma tag on the body text's line, centered on it.
            ImGui::AlignTextToFramePadding();
            const float line = ImGui::GetCursorPosY();
            ImGui::SetCursorPosY(line + (theme::fonts().body->FontSize - theme::fonts().label->FontSize) * 0.5f);
            ImGui::PushFont(theme::fonts().label);
            ImGui::TextColored(usable ? (is_bf2 ? theme::gold : theme::holo) : theme::faint, "%s",
                               is_bf2 ? "BATTLEFRONT II" : "GALAXIES");
            ImGui::PopFont();
            ImGui::SameLine();
            ImGui::SetCursorPosY(line);
            ImGui::TextUnformatted(path_utf8(c.source.path).c_str());
            ImGui::Indent(ImGui::GetFontSize() * 1.9f);
            ImGui::TextDisabled("%s (found by: %s)", c.source.note.c_str(), c.source.found_by.c_str());
            ImGui::Unindent(ImGui::GetFontSize() * 1.9f);
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    if (!error_.empty()) {
        ImGui::TextColored(theme::red, "%s", error_.c_str());
    } else if (!bf2) {
        ImGui::TextDisabled("Choose a Battlefront II install (its game folder).");
    } else if (!swg) {
        ImGui::TextDisabled("Choose at least one Galaxies source.");
    } else {
        ImGui::TextColored(theme::good, "Ready to check the files.");
    }
    if (theme::button("Check the files", true, bf2 && swg)) {
        error_.clear();
        run_async([this] { do_verify(); });
    }
    ImGui::SameLine();
    if (theme::button("Add a folder...")) {
        mutex_.unlock();
        add_folder();
        mutex_.lock();
    }
    if (!searched_full_) {
        ImGui::SameLine();
        if (theme::button("Search every drive")) {
            run_async([this] { do_search(true); });
        }
    }
}

void App::draw_verifying() {
    std::lock_guard lock(mutex_);
    theme::kicker("Checking");
    if (busy_) {
        theme::heading("Checking your files", true);
        ImGui::Spacing();
        wrapped(status_);
        if (total_ > 0) {
            theme::progress(float(double(done_) / double(total_)));
        }
        ImGui::Spacing();
        if (theme::button("Cancel")) {
            cancel_ = true;
        }
        return;
    }
    theme::heading(base_complete_ ? "Everything is there" : "Something is missing", true);
    ImGui::Spacing();
    ImGui::TextDisabled("Galaxies files identical to SOE's originals:");
    const char* names[][2] = {{"base", "Galaxies (needed)"}, {"jtl", "Jump to Lightspeed (optional)"},
                              {"rotw", "Rage of the Wookiees (optional)"}, {"tow", "Trials of Obi-Wan (optional)"}};
    for (const auto& [group, counts] : coverage_) {
        const char* label = group.c_str();
        for (const auto& n : names) {
            label = group == n[0] ? n[1] : label;
        }
        const bool all = counts.first == counts.second;
        ImGui::TextColored(all ? theme::good : theme::warn, "  %s  %-34s %llu of %llu", all ? "+" : "-", label,
                           static_cast<unsigned long long>(counts.first),
                           static_cast<unsigned long long>(counts.second));
    }
    ImGui::Spacing();
    if (base_complete_) {
        wrapped("Everything the game needs is there. Extracting takes about 10 minutes and 5 GB.");
        ImGui::Spacing();
        if (theme::button("Extract", true)) {
            const Setup setup = pending_;
            run_async([this, setup] { do_extract(setup); });
        }
    } else {
        wrapped("Some Galaxies files the game needs aren't among these folders as SOE shipped them (the list is in "
                "state\\logs\\missing_swg_files.tsv). Add another source, such as the Total Experience discs.");
        ImGui::Spacing();
    }
    ImGui::SameLine();
    if (theme::button("Back")) {
        screen_ = Screen::sources;
    }
}

void App::draw_extracting() {
    std::lock_guard lock(mutex_);
    theme::kicker("Setting up");
    theme::heading("Extracting assets from your games", true);
    ImGui::Spacing();
    const uint64_t total = std::max<uint64_t>(total_, 1);
    theme::progress(float(double(done_) / double(total)), std::format("{} of {} steps", done_.load(), total_.load()).c_str());
    ImGui::TextDisabled("Now: %s", status_.c_str());
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.012f, 0.024f, 0.055f, 0.7f));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::dim);
    if (ImGui::BeginChild("##log", ImVec2(0, -ImGui::GetFontSize() * 3.4f), ImGuiChildFlags_Borders)) {
        for (const auto& l : log_) {
            ImGui::TextUnformatted(l.c_str());
        }
        if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) {
            ImGui::SetScrollHereY(1.0f);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    if (theme::button("Pause")) {
        cancel_ = true;
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("  It carries on where it stopped next time.");
}

void App::draw_ready() {
    std::lock_guard lock(mutex_);
    const float s = theme::scale();
    if (!ImGui::BeginTable("##ready", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX)) {
        return;
    }
    ImGui::TableSetupColumn("account", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("deploy", ImGuiTableColumnFlags_WidthStretch, 1.0f);
    ImGui::TableSetupColumn("news", ImGuiTableColumnFlags_WidthStretch, 1.45f);
    ImGui::TableNextRow();

    // Left: the account.
    ImGui::TableSetColumnIndex(0);
    ImGui::PushItemWidth(-FLT_MIN);
    theme::kicker("Your account");
    if (signed_in_) {
        theme::heading(signed_in_->name.c_str(), true);
        ImGui::TextDisabled("Signed in. Online play uses this account.");
        ImGui::Spacing();
        if (theme::button("Sign out")) {
            signed_in_.reset();
            forget_sign_in(dir_);
        }
    } else {
        theme::heading("Sign in to play online");
        ImGui::Spacing();
        theme::field_label("Email");
        ImGui::InputText("##email", email_, sizeof(email_));
        theme::field_label("Password");
        const bool enter = ImGui::InputText("##password", password_, sizeof(password_),
                                            ImGuiInputTextFlags_Password | ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Spacing();
        if ((theme::button("Sign in", true, !busy_) || enter) && !busy_) {
            account_status_ = "Signing in...";
            account_error_.clear();
            std::string email = email_, password = password_;
            SecureZeroMemory(password_, sizeof(password_));
            run_async([this, email, password] { do_sign_in(email, password); });
        }
        ImGui::SameLine();
        if (theme::button("Create an account")) {
            ShellExecuteW(nullptr, L"open", L"https://swbfo.com/account.html#signup", nullptr, nullptr, SW_SHOWNORMAL);
        }
        ImGui::Spacing();
        if (theme::link("Forgot your password?")) {
            ShellExecuteW(nullptr, L"open", L"https://swbfo.com/account.html", nullptr, nullptr, SW_SHOWNORMAL);
        }
    }
    if (!account_status_.empty()) {
        ImGui::TextDisabled("%s", account_status_.c_str());
    }
    if (!account_error_.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(theme::red, "%s", account_error_.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::PopItemWidth();

    // Right: into the game.
    ImGui::TableSetColumnIndex(1);
    theme::kicker("Deploy");
    theme::heading("Ready", true);
    if (!version_.empty()) {
        ImGui::TextDisabled("Version %s (%s)%s", version_.c_str(), config_.channel.c_str(),
                            portable_ ? ", portable build" : "");
    }
    if (!notice_.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(theme::warn, "%s", notice_.c_str());
        ImGui::PopTextWrapPos();
    }
    if (!error_.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(theme::red, "%s", error_.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Dummy(ImVec2(0, 8 * s));
    const float wide = ImGui::GetContentRegionAvail().x;
    if (theme::button("Play online", true, signed_in_.has_value() && !busy_, wide, 58 * s)) {
        run_async([this] { do_play_online(); });
    }
    if (!signed_in_) {
        ImGui::TextDisabled("Sign in first to play online.");
    }
    if (theme::button("Play offline", false, true, wide)) {
        mutex_.unlock();
        play();
        mutex_.lock();
    }
    ImGui::Dummy(ImVec2(0, 8 * s));
    if (!portable_) {
        if (theme::button("Change game folders", false, true, wide, 36 * s)) {
            screen_ = Screen::welcome;
        }
    }
    if (theme::button("Open the logs", false, true, wide, 36 * s)) {
        const fs::path logs = dir_ / "state" / "logs";
        fs::create_directories(logs);
        ShellExecuteW(nullptr, L"open", logs.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    ImGui::Spacing();
    if (theme::link("Join the SWBFO Discord")) {
        ShellExecuteW(nullptr, L"open", L"https://discord.gg/8amYCakcZR", nullptr, nullptr, SW_SHOWNORMAL);
    }

    // Far right: the website's news.
    ImGui::TableSetColumnIndex(2);
    draw_news();
    ImGui::EndTable();
}

void App::start_news() {
    auto feed = std::make_shared<NewsFeed>();
    news_feed_ = feed;
    const std::string site = config_.site;
    const fs::path cache = dir_ / "state" / "news.json";
    const bool keep = !preview_;
    // Detached: a slow site must not hold up quitting. It touches only `feed`.
    std::thread([feed, site, cache, keep] {
        std::vector<NewsPost> posts;
        std::string error;
        bool stale = false;
        const HttpResponse r = http_get(site + "/news.json");
        try {
            if (r.status != 200) {
                throw std::runtime_error(r.status == 0 ? r.error : "HTTP " + std::to_string(r.status));
            }
            posts = parse_news(r.body, site);
            if (keep) {
                std::error_code ec;
                fs::create_directories(cache.parent_path(), ec);
                std::ofstream(cache, std::ios::binary | std::ios::trunc) << r.body;
            }
        } catch (const std::exception& e) {
            error = e.what();
            try {
                posts = parse_news(read_text(cache), site);
                stale = true;
            } catch (const std::exception&) {
                posts.clear();
            }
        }
        std::lock_guard lock(feed->mutex);
        feed->posts = std::move(posts);
        feed->error = error;
        feed->stale = stale;
        feed->done = true;
    }).detach();
}

void App::draw_news() {
    const float s = theme::scale();
    if (news_feed_ && !news_done_) {
        std::lock_guard lock(news_feed_->mutex);
        if (news_feed_->done) {
            news_ = std::move(news_feed_->posts);
            news_error_ = news_feed_->error;
            news_stale_ = news_feed_->stale;
            news_done_ = true;
            news_heights_.clear();
        }
    }
    theme::kicker("News");
    ImGui::Spacing();
    const float footer = ImGui::GetTextLineHeightWithSpacing() + 6 * s;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.012f, 0.024f, 0.055f, 0.55f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14 * s, 10 * s));
    const float box = std::max(ImGui::GetContentRegionAvail().y - footer, 90 * s);
    if (ImGui::BeginChild("##news", ImVec2(0, box), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding)) {
        if (!news_done_) {
            ImGui::TextDisabled("Loading the news...");
        } else if (news_.empty()) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextDisabled("The news couldn't be loaded%s. It's on swbfo.com.",
                                news_error_.empty() ? "" : (" (" + news_error_ + ")").c_str());
            ImGui::PopTextWrapPos();
        }
        if (news_stale_ && !news_.empty()) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(theme::warn, "Offline: the news as it was last seen.");
            ImGui::PopTextWrapPos();
            ImGui::Spacing();
        }
        const ImVec2 clip_min = ImGui::GetWindowDrawList()->GetClipRectMin();
        const ImVec2 clip_max = ImGui::GetWindowDrawList()->GetClipRectMax();
        const size_t shown = std::min<size_t>(news_.size(), 6);
        for (size_t p = 0; p < shown; ++p) {
            const NewsPost& post = news_[p];
            ImGui::PushID(int(p));
            if (p > 0) {
                ImGui::Dummy(ImVec2(0, 6 * s));
                ImGui::Separator();
                ImGui::Dummy(ImVec2(0, 4 * s));
            }
            // The tag and date, then the title: a link to the post on the site.
            ImGui::PushFont(theme::fonts().label);
            ImGui::TextColored(post.tag == "patch" ? theme::gold : theme::holo, "%s",
                               post.tag == "patch" ? "PATCH" : "NEWS");
            ImGui::PopFont();
            ImGui::SameLine(0, 10 * s);
            ImGui::TextDisabled("%s", news_date_text(post.date).c_str());
            NewsBlock title;
            title.kind = NewsBlock::heading;
            title.runs.push_back({post.title, true, post.url});
            news_text(title, 0);
            ImGui::Spacing();
            for (const NewsBlock& block : post.blocks) {
                const float width = ImGui::GetContentRegionAvail().x;
                const float y = ImGui::GetCursorScreenPos().y;
                const auto known = news_heights_.find(&block);
                // A block known to be off screen only takes its space.
                if (known != news_heights_.end() && known->second.first == width &&
                    (y + known->second.second < clip_min.y || y > clip_max.y)) {
                    ImGui::Dummy(ImVec2(width, known->second.second));
                    continue;
                }
                if (block.kind == NewsBlock::heading) {
                    ImGui::Dummy(ImVec2(0, 2 * s));
                    ImGui::PushFont(theme::fonts().label);
                    news_text(block, 0);
                    ImGui::PopFont();
                } else if (block.kind == NewsBlock::item) {
                    const ImVec2 at = ImGui::GetCursorScreenPos();
                    const float line = ImGui::GetTextLineHeight();
                    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(at.x + 5 * s, at.y + line * 0.55f), 2.2f * s,
                                                                ImGui::GetColorU32(theme::holo), 8);
                    news_text(block, 16 * s);
                } else {
                    news_text(block, 0);
                }
                // What it took, less the spacing the Dummy above adds back.
                news_heights_[&block] = {width, ImGui::GetCursorScreenPos().y - y - ImGui::GetStyle().ItemSpacing.y};
            }
            ImGui::Spacing();
            if (theme::link(post.tag == "patch" ? "These patch notes on swbfo.com" : "This post on swbfo.com")) {
                open_url(post.url);
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    if (theme::link("All news on swbfo.com")) {
        open_url(config_.site + "/news.html");
    }
}

void App::draw_failed() {
    std::lock_guard lock(mutex_);
    theme::kicker("Problem");
    theme::heading("Something went wrong", true);
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, theme::warn);
    wrapped(error_);
    ImGui::PopStyleColor();
    ImGui::Spacing();
    const auto setup = portable_ ? std::nullopt : load_setup(dir_);
    if (setup && game_installed()) {
        if (theme::button("Continue", true)) {
            error_.clear();
            const Setup s = *setup;
            run_async([this, s] { do_extract(s); });
        }
        ImGui::SameLine();
    }
    if (!portable_ && game_installed()) {
        if (theme::button("Choose game folders")) {
            error_.clear();
            screen_ = Screen::welcome;
        }
        ImGui::SameLine();
    }
    if (theme::button("Open the logs")) {
        const fs::path logs = dir_ / "state" / "logs";
        fs::create_directories(logs);
        ShellExecuteW(nullptr, L"open", logs.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    ImGui::SameLine();
    if (theme::button("Quit")) {
        quit_ = true;
    }
}

// Sample state for each screen, for looking at the launcher's design
// (`launcher.exe --preview ready`): no updates, searches or game.
void App::preview(const std::string& screen) {
    preview_ = true;
    std::lock_guard lock(mutex_);
    version_ = "2026.11.28.5";
    const auto source = [](SourceKind kind, const char* path, const char* note, const char* by, bool chosen) {
        Candidate c;
        c.source.kind = kind;
        c.source.path = path;
        c.source.note = note;
        c.source.found_by = by;
        c.chosen = chosen;
        return c;
    };
    candidates_ = {
        source(SourceKind::bf2, "C:\\Program Files (x86)\\Steam\\steamapps\\common\\Star Wars Battlefront II\\GameData",
               "Battlefront II (2005)", "Steam", true),
        source(SourceKind::swg_iso, "E:\\Discs\\SWG Total Experience", "5 disc images, 3.1 GB of cabinets", "chosen",
               true),
        source(SourceKind::swg_archives, "C:\\SWGEmu", "58 archives", "known folder", true),
        source(SourceKind::swg_encrypted, "C:\\Program Files\\SWG Restoration",
               "SWG Restoration: its archives are encrypted", "installed programs", false),
    };
    coverage_ = {{"base", {58, 58}}, {"jtl", {6, 6}}, {"rotw", {3, 3}}, {"tow", {2, 2}}};
    base_complete_ = true;
    status_ = "terrain: tatooine (2 of 10 planets)";
    log_ = {"read Battlefront II's ingame.lvl", "read Battlefront II's common.lvl", "converted 412 textures",
            "terrain: naboo", "terrain: tatooine"};
    done_ = 74;
    total_ = 196;
    update_bytes_ = 106u << 20;
    update_progress_.bytes = 41u << 20;
    install_to_ = "C:\\Users\\you\\AppData\\Local\\Programs\\SWBFO";
    target_free_ = uint64_t(212) << 30;
    assets_bytes_ = uint64_t(5300) << 20;
    if (screen == "install" || screen == "install-move") {
        moving_ = screen == "install-move";
        dir_ = "C:\\Users\\you\\Downloads\\SWBFO";
        screen_ = Screen::install;
    } else if (screen == "installing") {
        moving_ = true;
        status_ = "Copying to the new drive: terrain_tatooine.res";
        done_ = 2100;
        total_ = 5300;
        screen_ = Screen::installing;
    } else if (screen == "uninstall") {
        dir_ = install_to_;
        screen_ = Screen::uninstall;
    } else if (screen == "updating") {
        status_ = "Downloading version 2026.11.28.5...";
        screen_ = Screen::updating;
    } else if (screen == "welcome") {
        screen_ = Screen::welcome;
    } else if (screen == "searching") {
        status_ = "C:\\Program Files (x86)\\Steam\\steamapps\\common";
        done_ = 12408;
        screen_ = Screen::searching;
    } else if (screen == "sources") {
        screen_ = Screen::sources;
    } else if (screen == "verifying") {
        screen_ = Screen::verifying;
    } else if (screen == "extracting") {
        screen_ = Screen::extracting;
    } else if (screen == "failed") {
        error_ = "Not enough free space on C: 2.1 GB free, about 6.8 GB needed for the game's files. Move the whole "
                 "SWBFO folder (it's safe to move) to a drive with more room and start launcher.exe from there, or "
                 "free some space, then try again.";
        screen_ = Screen::failed;
    } else {
        if (screen == "ready-signed") {
            signed_in_ = SignedIn{"", "Zaalbar"};
        }
        screen_ = Screen::ready;
    }
}

} // namespace swbfo::launcher
