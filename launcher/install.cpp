#include "install.h"

#include <algorithm>
#include <cwctype>
#include <ctime>
#include <format>
#include <fstream>
#include <set>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <knownfolders.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>

#include "extract/process.h"
#include "update.h"

namespace fs = std::filesystem;
using swbfo::extract::path_utf8;
using swbfo::extract::widen;

namespace swbfo::launcher {

namespace {

constexpr char overlay_magic[8] = {'S', 'W', 'B', 'F', 'O', 'C', 'F', 'G'};
constexpr const wchar_t* uninstall_key = LR"(Software\Microsoft\Windows\CurrentVersion\Uninstall\SWBFO)";
constexpr const wchar_t* shortcut_name = L"SWBFO.lnk";

std::wstring lower(std::wstring s) {
    for (auto& c : s) {
        c = wchar_t(std::towlower(c));
    }
    return s;
}

// A comparable form of a folder: absolute, normalized, lowercase, no trailing slash.
std::wstring folder_key(const fs::path& p) {
    std::error_code ec;
    fs::path c = fs::weakly_canonical(fs::absolute(p, ec), ec);
    if (ec) {
        c = fs::absolute(p, ec).lexically_normal();
    }
    std::wstring s = lower(c.wstring());
    if (s.starts_with(LR"(\\?\)") && !s.starts_with(LR"(\\?\unc\)")) {
        s.erase(0, 4);
    }
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) {
        s.pop_back();
    }
    return s;
}

std::string win_error(DWORD err) {
    wchar_t* text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                   err, 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    std::string why = text ? path_utf8(fs::path(text)) : std::string();
    LocalFree(text);
    while (!why.empty() && (why.back() == '\n' || why.back() == '\r' || why.back() == ' ' || why.back() == '.')) {
        why.pop_back();
    }
    if (err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED || err == ERROR_LOCK_VIOLATION) {
        why += " (is the game running?)";
    }
    return why.empty() ? "error " + std::to_string(err) : why;
}

fs::path known_folder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p))) {
        out = p;
    }
    CoTaskMemFree(p);
    return out;
}

struct ComScope {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ComScope() = default;
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
    ~ComScope() {
        if (SUCCEEDED(hr)) {
            CoUninitialize();
        }
    }
};

void make_shortcut(const fs::path& lnk, const fs::path& target, const fs::path& dir) {
    IShellLinkW* link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) {
        throw std::runtime_error("couldn't make a shortcut (no shell link)");
    }
    link->SetPath(target.c_str());
    link->SetWorkingDirectory(dir.c_str());
    link->SetIconLocation(target.c_str(), 0);
    link->SetDescription(L"Start SWBFO");
    IPersistFile* file = nullptr;
    HRESULT hr = link->QueryInterface(IID_PPV_ARGS(&file));
    if (SUCCEEDED(hr)) {
        hr = file->Save(lnk.c_str(), TRUE);
        file->Release();
    }
    link->Release();
    if (FAILED(hr)) {
        throw std::runtime_error("couldn't write the shortcut " + path_utf8(lnk));
    }
}

fs::path shortcut_target(const fs::path& lnk) {
    IShellLinkW* link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) {
        return {};
    }
    fs::path out;
    IPersistFile* file = nullptr;
    if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))) {
        wchar_t path[MAX_PATH * 4] = {};
        if (SUCCEEDED(file->Load(lnk.c_str(), STGM_READ)) &&
            SUCCEEDED(link->GetPath(path, int(std::size(path)), nullptr, SLGP_RAWPATH))) {
            out = path;
        }
        file->Release();
    }
    link->Release();
    return out;
}

void set_string(HKEY key, const wchar_t* name, const std::wstring& value) {
    RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                   DWORD((value.size() + 1) * sizeof(wchar_t)));
}

void set_dword(HKEY key, const wchar_t* name, DWORD value) {
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
}

DWORD kilobytes(uint64_t bytes) {
    return DWORD(std::min<uint64_t>(bytes / 1024, 0xffffffffu));
}

} // namespace

std::optional<Overlay> read_overlay(const fs::path& exe) {
    std::ifstream in(exe, std::ios::binary | std::ios::ate);
    if (!in) {
        return std::nullopt;
    }
    const uint64_t size = uint64_t(in.tellg());
    if (size < 12) {
        return std::nullopt;
    }
    char tail[12];
    in.seekg(std::streamoff(size - 12));
    in.read(tail, 12);
    if (!in || !std::equal(tail + 4, tail + 12, overlay_magic)) {
        return std::nullopt;
    }
    const uint32_t len = uint32_t(uint8_t(tail[0])) | uint32_t(uint8_t(tail[1])) << 8 |
                         uint32_t(uint8_t(tail[2])) << 16 | uint32_t(uint8_t(tail[3])) << 24;
    if (len > 65536 || len + 12 > size) {
        return std::nullopt;
    }
    Overlay o;
    o.exe_size = size - 12 - len;
    o.cfg.resize(len);
    in.seekg(std::streamoff(o.exe_size));
    in.read(o.cfg.data(), len);
    if (!in) {
        return std::nullopt;
    }
    return o;
}

std::string overlay_bytes(const std::string& cfg) {
    std::string out = cfg;
    const uint32_t len = uint32_t(cfg.size());
    for (int i = 0; i < 4; ++i) {
        out += char((len >> (8 * i)) & 0xff);
    }
    out.append(overlay_magic, 8);
    return out;
}

std::string copy_launcher(const fs::path& exe, const fs::path& dest) {
    std::error_code ec;
    if (fs::equivalent(exe, dest, ec)) {
        return {};
    }
    fs::create_directories(dest.parent_path(), ec);
    const auto overlay = read_overlay(exe);
    const fs::path temp = dest.string() + ".new";
    {
        std::ifstream in(exe, std::ios::binary);
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!in || !out) {
            return "couldn't write " + path_utf8(temp);
        }
        uint64_t left = overlay ? overlay->exe_size : UINT64_MAX;
        std::vector<char> buf(1 << 20);
        while (left > 0 && in) {
            in.read(buf.data(), std::streamsize(std::min<uint64_t>(left, buf.size())));
            const auto got = in.gcount();
            out.write(buf.data(), got);
            left -= uint64_t(got);
        }
        if (!out) {
            return "couldn't write " + path_utf8(temp);
        }
    }
    if (!MoveFileExW(temp.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        const DWORD err = GetLastError();
        fs::remove(temp, ec);
        return "couldn't write " + path_utf8(dest) + ": " + win_error(err);
    }
    return {};
}

fs::path default_install_dir() {
    fs::path programs = known_folder(FOLDERID_UserProgramFiles);
    if (programs.empty()) {
        programs = known_folder(FOLDERID_LocalAppData) / "Programs";
    }
    return programs / "SWBFO";
}

fs::path install_target(const fs::path& picked) {
    std::error_code ec;
    if (lower(picked.filename().wstring()) == L"swbfo") {
        return picked;
    }
    if (!fs::exists(picked, ec) || fs::is_empty(picked, ec)) {
        return picked;
    }
    return picked / "SWBFO";
}

bool holds_install(const fs::path& dir) {
    std::error_code ec;
    return fs::exists(dir / "launcher.cfg", ec) || fs::is_directory(dir / "game", ec);
}

bool same_folder(const fs::path& a, const fs::path& b) {
    return folder_key(a) == folder_key(b);
}

bool folder_within(const fs::path& inner, const fs::path& outer) {
    const std::wstring i = folder_key(inner), o = folder_key(outer);
    return i == o || (i.size() > o.size() && i.starts_with(o) && (o.back() == L'\\' || i[o.size()] == L'\\'));
}

std::vector<std::string> install_entries(const fs::path& dir) {
    std::set<std::string> names = {"launcher.cfg", "game", "tools", "state"};
    if (const auto installed = installed_manifest(dir)) {
        for (const auto& f : installed->files) {
            names.insert(f.path.substr(0, f.path.find('/')));
        }
    }
    names.erase("launcher.exe");
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& n : names) {
        if (!n.empty() && n != "." && n != ".." && fs::exists(dir / extract::utf8_path(n), ec)) {
            out.push_back(n);
        }
    }
    return out;
}

uint64_t folder_bytes(const fs::path& dir) {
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

uint64_t install_bytes(const fs::path& dir) {
    std::error_code ec;
    uint64_t total = fs::file_size(dir / "launcher.exe", ec);
    total = ec ? 0 : total;
    for (const auto& e : install_entries(dir)) {
        const fs::path p = dir / extract::utf8_path(e);
        if (fs::is_directory(p, ec)) {
            total += folder_bytes(p);
        } else {
            const uint64_t size = fs::file_size(p, ec);
            total += ec ? 0 : size;
        }
    }
    return total;
}

namespace {

struct CopyState {
    uint64_t base = 0;
    uint64_t total = 0;
    const MoveProgress* progress = nullptr;
    std::string name;
};

DWORD CALLBACK copy_progress(LARGE_INTEGER, LARGE_INTEGER transferred, LARGE_INTEGER, LARGE_INTEGER, DWORD, DWORD,
                             HANDLE, HANDLE, LPVOID data) {
    auto* s = static_cast<CopyState*>(data);
    if (s->progress && *s->progress) {
        (*s->progress)(s->base + uint64_t(transferred.QuadPart), s->total, s->name);
    }
    return PROGRESS_CONTINUE;
}

// Copies a file or a folder tree. Returns an error, or empty.
std::string copy_tree(const fs::path& from, const fs::path& to, CopyState& state) {
    std::error_code ec;  // the walk's
    const auto copy_file = [&](const fs::path& src, const fs::path& dst) -> std::string {
        std::error_code e;
        fs::create_directories(dst.parent_path(), e);
        const uint64_t size = fs::file_size(src, e);
        state.name = path_utf8(src.filename());
        if (!CopyFileExW(src.c_str(), dst.c_str(), copy_progress, &state, nullptr, 0)) {
            return "couldn't copy " + path_utf8(src) + ": " + win_error(GetLastError());
        }
        state.base += size;
        return {};
    };
    std::error_code e;
    if (!fs::is_directory(from, e)) {
        return copy_file(from, to);
    }
    fs::create_directories(to, e);
    for (fs::recursive_directory_iterator it(from, ec), end; !ec && it != end; it.increment(ec)) {
        const fs::path dst = to / it->path().lexically_relative(from);
        if (it->is_directory(e)) {
            fs::create_directories(dst, e);
        } else if (it->is_regular_file(e)) {
            if (std::string err = copy_file(it->path(), dst); !err.empty()) {
                return err;
            }
        }
    }
    return ec ? "couldn't read " + path_utf8(from) + ": " + ec.message() : std::string();
}

} // namespace

std::string move_install(const fs::path& from, const fs::path& to, const MoveProgress& progress) {
    std::error_code ec;
    if (same_folder(from, to)) {
        return {};
    }
    if (folder_within(to, from)) {
        return "can't move the game into a folder inside its own (" + path_utf8(to) + ")";
    }
    const auto entries = install_entries(from);
    fs::create_directories(to, ec);
    if (ec) {
        return "couldn't make " + path_utf8(to) + ": " + ec.message();
    }
    for (const auto& e : entries) {
        if (fs::exists(to / extract::utf8_path(e), ec)) {
            return path_utf8(to) + " already holds a " + e + ": choose an empty folder";
        }
    }
    // One drive: rename each entry, and undo them all if one won't go.
    std::vector<std::string> moved;
    bool copy = false;
    for (const auto& e : entries) {
        const fs::path src = from / extract::utf8_path(e), dst = to / extract::utf8_path(e);
        if (MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_WRITE_THROUGH)) {
            moved.push_back(e);
            continue;
        }
        const DWORD err = GetLastError();
        if (err == ERROR_NOT_SAME_DEVICE && moved.empty()) {
            copy = true;
            break;
        }
        for (const auto& m : moved) {
            MoveFileExW((to / extract::utf8_path(m)).c_str(), (from / extract::utf8_path(m)).c_str(), 0);
        }
        return "couldn't move " + e + ": " + win_error(err);
    }
    if (!copy) {
        return {};
    }
    // Another drive: copy it all, then remove the originals.
    CopyState state;
    state.progress = &progress;
    for (const auto& e : entries) {
        const fs::path src = from / extract::utf8_path(e);
        state.total += fs::is_directory(src, ec) ? folder_bytes(src) : fs::file_size(src, ec);
    }
    const fs::space_info space = fs::space(to, ec);
    if (!ec && space.available < state.total + (uint64_t(200) << 20)) {
        return std::format("not enough room on {}: {:.1f} GB free, {:.1f} GB needed",
                           path_utf8(to.root_name()), double(space.available) / 1e9, double(state.total) / 1e9);
    }
    for (const auto& e : entries) {
        if (std::string err = copy_tree(from / extract::utf8_path(e), to / extract::utf8_path(e), state);
            !err.empty()) {
            for (const auto& undo : entries) {
                fs::remove_all(to / extract::utf8_path(undo), ec);
            }
            return err;
        }
    }
    for (const auto& e : entries) {
        fs::remove_all(from / extract::utf8_path(e), ec);
    }
    return {};
}

std::optional<fs::path> registered_install() {
    wchar_t buf[MAX_PATH * 4] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, uninstall_key, L"InstallLocation", RRF_RT_REG_SZ, nullptr, buf, &size) !=
            ERROR_SUCCESS ||
        !buf[0]) {
        return std::nullopt;
    }
    return fs::path(buf);
}

void register_install(const fs::path& dir, bool desktop_shortcut, uint64_t bytes) {
    const fs::path exe = dir / "launcher.exe";
    {
        ComScope com;
        make_shortcut(known_folder(FOLDERID_Programs) / shortcut_name, exe, dir);
        if (desktop_shortcut) {
            make_shortcut(known_folder(FOLDERID_Desktop) / shortcut_name, exe, dir);
        }
    }
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, uninstall_key, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS) {
        throw std::runtime_error("couldn't add SWBFO to Windows' installed apps");
    }
    std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &now);
    wchar_t date[16];
    std::wcsftime(date, std::size(date), L"%Y%m%d", &local);
    set_string(key, L"DisplayName", L"SWBFO");
    set_string(key, L"DisplayIcon", exe.wstring() + L",0");
    set_string(key, L"InstallLocation", dir.wstring());
    set_string(key, L"UninstallString", L"\"" + exe.wstring() + L"\" --uninstall");
    set_string(key, L"Publisher", L"SWBFO (unofficial fan project)");
    set_string(key, L"URLInfoAbout", L"https://swbfo.com");
    set_string(key, L"HelpLink", L"https://swbfo.com");
    set_string(key, L"InstallDate", date);
    set_dword(key, L"NoModify", 1);
    set_dword(key, L"NoRepair", 1);
    set_dword(key, L"EstimatedSize", kilobytes(bytes));
    RegCloseKey(key);
}

void update_registration(const fs::path& dir, const std::string& version, std::optional<uint64_t> bytes) {
    const auto registered = registered_install();
    if (!registered || !same_folder(*registered, dir)) {
        return;
    }
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, uninstall_key, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return;
    }
    if (!version.empty()) {
        set_string(key, L"DisplayVersion", widen(version));
    }
    if (bytes) {
        set_dword(key, L"EstimatedSize", kilobytes(*bytes));
    }
    RegCloseKey(key);
}

void unregister_install(const fs::path& dir) {
    {
        ComScope com;
        for (const auto& folder : {known_folder(FOLDERID_Programs), known_folder(FOLDERID_Desktop)}) {
            const fs::path lnk = folder / shortcut_name;
            std::error_code ec;
            if (!folder.empty() && fs::exists(lnk, ec) && folder_within(shortcut_target(lnk).parent_path(), dir)) {
                fs::remove(lnk, ec);
            }
        }
    }
    const auto registered = registered_install();
    if (registered && same_folder(*registered, dir)) {
        RegDeleteKeyW(HKEY_CURRENT_USER, uninstall_key);
    }
}

std::string remove_install(const fs::path& dir, bool keep_assets) {
    std::vector<fs::path> doomed;
    std::error_code ec;
    for (const auto& e : install_entries(dir)) {
        const fs::path p = dir / extract::utf8_path(e);
        if (keep_assets && e == "game") {
            for (const auto& child : fs::directory_iterator(p, ec)) {
                if (lower(child.path().filename().wstring()) != L"imported_assets") {
                    doomed.push_back(child.path());
                }
            }
        } else if (keep_assets && e == "state") {
            for (const char* name : {"account.dat", "join_token.txt", "staging"}) {
                doomed.push_back(p / name);
            }
        } else {
            doomed.push_back(p);
        }
    }
    // Files can stay locked a moment after the launcher or game exits. The
    // launcher goes last, so if something won't go the uninstall entry still works.
    std::string error;
    for (int attempt = 0; attempt < 5; ++attempt) {
        error.clear();
        for (const auto& p : doomed) {
            fs::remove_all(p, ec);
            if (ec && error.empty()) {
                error = "couldn't remove " + path_utf8(p) + ": " + ec.message();
            }
        }
        if (error.empty()) {
            break;
        }
        Sleep(1000);
    }
    if (!error.empty()) {
        return error;
    }
    fs::remove(dir / "launcher.old.exe", ec);
    fs::remove(dir / "launcher.exe", ec);
    if (ec) {
        return "couldn't remove " + path_utf8(dir / "launcher.exe") + ": " + ec.message();
    }
    fs::remove(dir, ec);  // only if nothing else is in it
    return {};
}

} // namespace swbfo::launcher
