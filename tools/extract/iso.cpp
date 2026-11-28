#include "extract/iso.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <map>
#include <stdexcept>

#include "extract/process.h"

namespace fs = std::filesystem;

namespace swbfo::extract {

namespace {

constexpr uint64_t sector_size = 2048;

uint32_t le32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

std::string lower(std::string s) {
    for (char& c : s) {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

// UCS-2 big-endian (Joliet) to UTF-8.
std::string from_ucs2be(const uint8_t* p, size_t n) {
    std::string out;
    for (size_t i = 0; i + 1 < n; i += 2) {
        const uint32_t c = uint32_t(p[i]) << 8 | p[i + 1];
        if (c < 0x80) {
            out += char(c);
        } else if (c < 0x800) {
            out += char(0xC0 | (c >> 6));
            out += char(0x80 | (c & 0x3F));
        } else {
            out += char(0xE0 | (c >> 12));
            out += char(0x80 | ((c >> 6) & 0x3F));
            out += char(0x80 | (c & 0x3F));
        }
    }
    return out;
}

struct Reader {
    std::ifstream in;
    explicit Reader(const fs::path& image) : in(image, std::ios::binary) {
        if (!in) {
            throw std::runtime_error("can't open " + path_utf8(image));
        }
    }
    std::vector<uint8_t> read(uint64_t sector, uint64_t size) {
        std::vector<uint8_t> out(static_cast<size_t>(size));
        in.seekg(std::streamoff(sector * sector_size));
        in.read(reinterpret_cast<char*>(out.data()), std::streamsize(size));
        if (uint64_t(in.gcount()) != size) {
            throw std::runtime_error("the image is cut short");
        }
        return out;
    }
};

} // namespace

std::vector<IsoFile> list_iso(const fs::path& image) {
    Reader r(image);
    // Volume descriptors from sector 16: the primary one, and Joliet's
    // (a supplementary one with a UCS-2 escape sequence), up to the terminator.
    std::array<uint8_t, 34> root{};
    bool have_primary = false, joliet = false;
    for (uint64_t s = 16; s < 64; ++s) {
        const auto d = r.read(s, sector_size);
        if (std::string(reinterpret_cast<const char*>(d.data() + 1), 5) != "CD001") {
            throw std::runtime_error(path_utf8(image) + " isn't an ISO 9660 disc image");
        }
        if (d[0] == 1 && !have_primary && !joliet) {
            std::copy(d.begin() + 156, d.begin() + 190, root.begin());
            have_primary = true;
        } else if (d[0] == 2 && d[88] == '%' && d[89] == '/' && (d[90] == '@' || d[90] == 'C' || d[90] == 'E')) {
            std::copy(d.begin() + 156, d.begin() + 190, root.begin());
            joliet = true;
        } else if (d[0] == 255) {
            break;
        }
    }
    if (!have_primary && !joliet) {
        throw std::runtime_error(path_utf8(image) + " has no volume descriptor");
    }
    std::vector<IsoFile> files;
    struct Dir {
        std::string path;
        uint64_t sector, size;
    };
    std::vector<Dir> stack{{"", le32(root.data() + 2), le32(root.data() + 10)}};
    size_t directories = 0;
    while (!stack.empty()) {
        const Dir dir = stack.back();
        stack.pop_back();
        if (++directories > 100000 || dir.size > (64u << 20)) {
            throw std::runtime_error(path_utf8(image) + ": its directory tree doesn't make sense");
        }
        const auto data = r.read(dir.sector, dir.size);
        for (size_t at = 0; at < data.size();) {
            const uint8_t length = data[at];
            if (length == 0) {  // records don't cross sectors: on to the next one
                at = (at / sector_size + 1) * sector_size;
                continue;
            }
            if (length < 34 || at + length > data.size()) {
                break;
            }
            const uint8_t* rec = data.data() + at;
            at += length;
            const uint8_t name_length = rec[32];
            if (33u + name_length > length) {
                continue;
            }
            const uint8_t* raw = rec + 33;
            if (name_length == 1 && (raw[0] == 0 || raw[0] == 1)) {
                continue;  // "." and ".."
            }
            std::string name = joliet ? from_ucs2be(raw, name_length) : std::string(reinterpret_cast<const char*>(raw),
                                                                                    name_length);
            const bool is_dir = rec[25] & 2;
            if (!is_dir) {
                name = name.substr(0, name.find(';'));  // ";1" version
                while (!name.empty() && name.back() == '.') {
                    name.pop_back();
                }
            }
            const std::string path = dir.path.empty() ? name : dir.path + "/" + name;
            if (is_dir) {
                stack.push_back({path, le32(rec + 2), le32(rec + 10)});
            } else {
                files.push_back({path, le32(rec + 2), le32(rec + 10)});
            }
        }
    }
    return files;
}

std::string copy_from_iso(const fs::path& image, const IsoFile& file, const fs::path& dest,
                          const std::function<void(uint64_t)>& on_bytes, const std::atomic<bool>* cancel) {
    std::ifstream in(image, std::ios::binary);
    if (!in) {
        return "can't open " + path_utf8(image);
    }
    std::error_code ec;
    fs::create_directories(dest.parent_path(), ec);
    const fs::path part = dest.string() + ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        if (!out) {
            return "can't write " + path_utf8(part);
        }
        in.seekg(std::streamoff(file.sector * sector_size));
        std::vector<char> buffer(1 << 20);
        for (uint64_t left = file.size; left > 0;) {
            if (cancel && cancel->load()) {
                return "cancelled";
            }
            const auto n = std::streamsize(std::min<uint64_t>(left, buffer.size()));
            in.read(buffer.data(), n);
            if (in.gcount() != n) {
                return path_utf8(image) + " is cut short";
            }
            out.write(buffer.data(), n);
            if (!out) {
                return "can't write " + path_utf8(part) + " (is the disk full?)";
            }
            left -= uint64_t(n);
            if (on_bytes) {
                on_bytes(uint64_t(n));
            }
        }
    }
    fs::rename(part, dest, ec);
    return ec ? "can't write " + path_utf8(dest) + ": " + ec.message() : "";
}

std::vector<IsoCabFile> find_iso_cabs(const fs::path& dir) {
    std::map<std::string, IsoCabFile> found;  // lower-case name -> where
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
        if (!entry.is_regular_file(ec) || lower(path_utf8(entry.path().extension())) != ".iso") {
            continue;
        }
        std::vector<IsoFile> files;
        try {
            files = list_iso(entry.path());
        } catch (const std::exception&) {
            continue;  // not a readable image: not ours
        }
        for (const IsoFile& f : files) {
            if (f.path.find('/') != std::string::npos) {
                continue;  // InstallShield's set sits at a disc's root
            }
            const std::string name = lower(f.path);
            const bool cab = name.starts_with("data") && name.ends_with(".cab");
            if (name == "data1.hdr" || cab) {
                found.emplace(name, IsoCabFile{entry.path(), f});
            }
        }
    }
    if (!found.contains("data1.hdr") || !found.contains("data1.cab")) {
        return {};
    }
    std::vector<IsoCabFile> set;
    for (auto& [name, file] : found) {
        set.push_back(std::move(file));
    }
    return set;
}

std::string gather_iso_cabs(const std::vector<IsoCabFile>& set, const fs::path& out_dir,
                            const std::function<void(uint64_t, uint64_t, const std::string&)>& on_progress,
                            const std::atomic<bool>* cancel) {
    uint64_t total = 0, done = 0;
    for (const auto& f : set) {
        total += f.file.size;
    }
    for (const auto& f : set) {
        const fs::path dest = out_dir / f.file.path;
        std::error_code ec;
        if (fs::is_regular_file(dest, ec) && fs::file_size(dest, ec) == f.file.size) {
            done += f.file.size;  // copied on an earlier run
            continue;
        }
        if (on_progress) {
            on_progress(done, total, f.file.path);
        }
        const std::string err = copy_from_iso(f.image, f.file, dest,
                                              [&](uint64_t n) {
                                                  done += n;
                                                  if (on_progress) {
                                                      on_progress(done, total, f.file.path);
                                                  }
                                              },
                                              cancel);
        if (!err.empty()) {
            return err;
        }
    }
    return {};
}

} // namespace swbfo::extract
