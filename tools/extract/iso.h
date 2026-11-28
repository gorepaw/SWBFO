#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace swbfo::extract {

// ISO 9660 disc images (docs/DISTRIBUTION.md): the Total Experience is often
// kept as five CD images rather than discs or copied files. Their files are
// read straight out of the images, with no mounting (which can need admin
// rights) and no extra tools.

struct IsoFile {
    std::string path;   // inside the image, "/"-separated (Joliet names when the image has them)
    uint64_t sector = 0;
    uint64_t size = 0;
};

// The files in an image. Throws std::runtime_error if it isn't ISO 9660.
std::vector<IsoFile> list_iso(const std::filesystem::path& image);

// Copies one file out of an image to `dest` (through a .part file). Returns
// an error message, or empty. Calls on_bytes with each chunk's size.
std::string copy_from_iso(const std::filesystem::path& image, const IsoFile& file, const std::filesystem::path& dest,
                          const std::function<void(uint64_t)>& on_bytes = {},
                          const std::atomic<bool>* cancel = nullptr);

// An InstallShield set spread over a folder's disc images: data1.hdr and
// every data*.cab, and which image each is in. Empty if no image there holds
// a data1.hdr.
struct IsoCabFile {
    std::filesystem::path image;
    IsoFile file;
};
std::vector<IsoCabFile> find_iso_cabs(const std::filesystem::path& dir);

// Copies a set found by find_iso_cabs into out_dir, all in one folder as the
// cabinet reader wants them. Files already there with the right size are
// kept, so a cancelled copy resumes. Returns an error message, or empty.
std::string gather_iso_cabs(const std::vector<IsoCabFile>& set, const std::filesystem::path& out_dir,
                            const std::function<void(uint64_t done, uint64_t total, const std::string&)>& on_progress = {},
                            const std::atomic<bool>* cancel = nullptr);

} // namespace swbfo::extract
