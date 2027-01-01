// swgtool: inspect SWG TRE archives, build reference manifests, and measure how
// much of a reference an install contains.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <numbers>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "bf2/animation.h"
#include "bf2/combo.h"
#include "bf2/hash.h"
#include "bf2/ucfb.h"
#include "retarget/retarget.h"
#include "swg/appearance.h"
#include "swg/appearance_collision.h"
#include "swg/building_export.h"
#include "swg/character_export.h"
#include "swg/city_export.h"
#include "swg/structure_export.h"
#include "swg/decor_export.h"
#include "swg/datatable.h"
#include "swg/body_clips.h"
#include "swg/keyframe_animation.h"
#include "swg/object_template.h"
#include "swg/particle_export.h"
#include "swg/gltf_assets.h"
#include "swg/iff.h"
#include "swg/image.h"
#include "swg/terrain.h"
#include "swg/world_snapshot.h"
#include "swg/manifest.h"
#include "swg/portal_layout.h"
#include "swg/skinned_mesh.h"
#include "swg/static_mesh.h"
#include "swg/string_table.h"
#include "swg/ship_export.h"
#include "swg/tre_archive.h"
#include "swg/tre_scan.h"
#include "swg/ui_skin.h"
#include "swbfo/core/flora.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/items.h"
#include "swbfo/core/species.h"
#include "swbfo/core/world.h"

namespace {

using namespace swbfo;
using namespace swbfo::swg;

constexpr const char* usage = R"(usage:
  swgtool list <archive.tre>
  swgtool manifest <dir> --name <name> --source <text> -o <out.tsv>
  swgtool coverage <manifest.tsv> <dir> [--missing <out.tsv>]
  swgtool verify <x.sources> [--missing <out.tsv>]
  swgtool groups <manifest.tsv> [--list <group>]
  swgtool iff <archive.tre|dir> <path> [--full]
  swgtool iff-check <dir>
  swgtool extract <dir> <path> <out_file>
  swgtool extract-list <dir> <list.txt> <out_dir>

<dir> is a folder of .tre archives, or a .sources file naming a reference
manifest and source folders (lines "manifest <tsv>", "source <dir>"): then only
files byte-identical to the reference's are read.
  swgtool datatable <dir> <path.iff> [--match <text>]
  swgtool export-socials <dir> <out.tsv>
  swgtool export-character <dir> <out_dir> (--name <name> --sat <path.sat>... | --template <object/mobile/...iff>)
                           [--weapon <path.lod>]
                           [--bf2-lvl <ingame.lvl> --bf2-bank <bank>... --anim <name>...] [--swg-anim <path.ans>...]
                           [--body-clips [--clips-from <ini>]] [--humanoid-names] [--bf2-sabre <_lvl_pc dir>]
  swgtool export-species <dir> <out_dir> [--bf2-lvl <ingame.lvl> [--bf2-melee <side/all.lvl>]] [--species <id>]
                         [--max-hairs <n>] [--clips-from <ini>] [--emotes] [--social] [--bf2-sabre <_lvl_pc dir>]
  swgtool export-items <dir> <out_dir> [--catalog <swg_catalog.ini>] [--props <held_props.ini>] [--only <item id>]...
  swgtool export-vehicles <dir> <out_dir>
  swgtool export-ships <dir> <out_dir> [--only <id>]...
  swgtool export-effects <dir> <out_dir> <path.prt|path.cef|path.apt>...
  swgtool bake-terrain <dir> <out_prefix> --trn <path.trn> --center <x> <z> --samples <n> --spacing <m>
                       [--snapshot <path.ws>] [--lake-beds <path.ws>] [--pad-ramps <degrees>]
                       [--fit-objects <path.ws>] [--trails <hub.ini>]... [--places <hub.ini>]... [--void <height>]
  swgtool pad-check <dir> <bake_prefix> [--snapshot <path.ws>] [--hub <hub.ini>]... [--rise <m>] [--drop <m>]
  swgtool export-flora <dir> <bake_prefix> --trn <path.trn> [--trails <hub.ini>]...
  swgtool terrain-trace <dir> --trn <path.trn> --at <x> <z>
  swgtool export-water <dir> <out_prefix> --trn <path.trn>
  swgtool ground-preview <dir> <bake_prefix> --trn <path.trn>
  swgtool export-building <dir> <out_dir> --pob <path.pob> --name <name> [--restore-deleted]
  swgtool pob-check <dir>
  swgtool snapshot <dir> <path.ws> [--match <text>] [--near <x> <z> <radius>] [--inside <id>]
  swgtool export-structures <dir> <structures.ini> <out_dir>
  swgtool decor-catalog <dir> <decor.ini>
  swgtool export-decor <dir> <catalog.ini> <out_dir>
  swgtool export-city <dir> <bake_prefix> --snapshot <path.ws> --center <x> <z> --radius <m> [--hub <hub.ini>]...
  swgtool export-city <dir> <bake_prefix> --snapshot <path.ws> --area <name> <x> <z> <radius>...
                     [--site|--open-site <name> <x> <z> <radius>]... [--hub <hub.ini>]... [--restore-deleted]
  swgtool export-people <dir> <bake_prefix> --hub <hub.ini> [--bf2-lvl <ingame.lvl>]
  swgtool export-ui-skin <dir> <out_dir>
)";

// Returns the value following `flag` in args, or an empty string.
std::string option(const std::vector<std::string>& args, const std::string& flag) {
    const auto it = std::find(args.begin(), args.end(), flag);
    return it != args.end() && it + 1 != args.end() ? *(it + 1) : std::string();
}

// Every value following `flag` in args (the flag may repeat).
std::vector<std::string> options(const std::vector<std::string>& args, const std::string& flag) {
    std::vector<std::string> values;
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == flag) {
            values.push_back(args[i + 1]);
        }
    }
    return values;
}

std::string megabytes(uint64_t bytes) {
    return std::format("{:.1f} MB", double(bytes) / (1024.0 * 1024.0));
}

std::string percent(uint64_t part, uint64_t whole) {
    return whole == 0 ? "-" : std::format("{:.1f}%", 100.0 * double(part) / double(whole));
}

void print_errors(const std::vector<std::string>& errors) {
    if (errors.empty()) {
        return;
    }
    std::cerr << errors.size() << " errors:\n";
    for (size_t i = 0; i < errors.size() && i < 20; ++i) {
        std::cerr << "  " << errors[i] << "\n";
    }
    if (errors.size() > 20) {
        std::cerr << "  ...\n";
    }
}

int cmd_list(const std::vector<std::string>& args) {
    if (args.size() < 1) {
        std::cerr << usage;
        return 2;
    }
    TreArchive tre(args[0]);
    std::cout << std::format("TRE version {:04}, {} files\n", tre.version(), tre.entries().size());
    for (const TreEntry& entry : tre.entries()) {
        std::cout << std::format("{:>10} {:>10} {} {}\n", entry.size, entry.compressed_size,
                                 entry.compressor == tre_compressor_zlib ? "z" : "-", entry.path);
    }
    return 0;
}

int cmd_manifest(const std::vector<std::string>& args) {
    const std::string name = option(args, "--name");
    const std::string source = option(args, "--source");
    const std::string out_path = option(args, "-o");
    if (args.empty() || name.empty() || source.empty() || out_path.empty()) {
        std::cerr << usage;
        return 2;
    }

    ScanResult scan = scan_tre_directory(args[0], std::cerr);
    print_errors(scan.errors);
    if (!scan.errors.empty()) {
        std::cerr << "refusing to write a manifest from a scan with errors\n";
        return 1;
    }

    Manifest manifest{name, source, std::move(scan.entries)};
    std::ofstream out(out_path, std::ios::binary);
    write_manifest(manifest, out);
    if (!out) {
        std::cerr << "failed to write " << out_path << "\n";
        return 1;
    }
    std::cerr << std::format("wrote {} entries from {} archives to {}\n", manifest.entries.size(),
                             scan.archive_count, out_path);
    return 0;
}

// For every unique path in the reference, decide how the install relates to it.
enum class Status { matched, moved, changed, absent };

const char* status_name(Status status) {
    switch (status) {
    case Status::matched: return "matched";
    case Status::moved: return "moved";
    case Status::changed: return "changed";
    case Status::absent: return "absent";
    }
    return "?";
}

struct Tally {
    uint64_t count[4] = {};
    uint64_t bytes[4] = {};
    uint64_t total_count = 0;
    uint64_t total_bytes = 0;

    void add(Status status, uint64_t size) {
        count[int(status)] += 1;
        bytes[int(status)] += size;
        total_count += 1;
        total_bytes += size;
    }
};

int cmd_coverage(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    std::ifstream manifest_file(args[0], std::ios::binary);
    if (!manifest_file) {
        std::cerr << "cannot open " << args[0] << "\n";
        return 1;
    }
    const Manifest reference = read_manifest(manifest_file);

    // Reference: path -> every SOE version of it (hash, size).
    std::map<std::string, std::vector<const ManifestEntry*>> reference_by_path;
    std::unordered_set<std::string> reference_hashes;
    for (const ManifestEntry& entry : reference.entries) {
        reference_by_path[entry.path].push_back(&entry);
        reference_hashes.insert(entry.sha256);
    }

    const ScanResult install = scan_tre_directory(args[1], std::cerr);
    print_errors(install.errors);

    std::unordered_map<std::string, std::unordered_set<std::string>> install_by_path;
    std::unordered_set<std::string> install_hashes;
    uint64_t other_count = 0;
    uint64_t other_bytes = 0;
    for (const ManifestEntry& entry : install.entries) {
        install_by_path[entry.path].insert(entry.sha256);
        install_hashes.insert(entry.sha256);
        if (!reference_hashes.contains(entry.sha256)) {
            ++other_count;
            other_bytes += entry.size;
        }
    }

    const std::map<std::string, std::string> groups = path_content_groups(reference);
    Tally total;
    std::map<std::string, Tally> by_folder;
    std::map<std::string, Tally> by_group;
    std::vector<std::pair<Status, std::string>> not_matched;

    for (const auto& [path, versions] : reference_by_path) {
        const auto installed = install_by_path.find(path);
        const auto in_install_at_path = [&](const ManifestEntry* v) {
            return installed != install_by_path.end() && installed->second.contains(v->sha256);
        };
        const auto in_install_anywhere = [&](const ManifestEntry* v) { return install_hashes.contains(v->sha256); };

        Status status = Status::absent;
        if (std::any_of(versions.begin(), versions.end(), in_install_at_path)) {
            status = Status::matched;
        } else if (std::any_of(versions.begin(), versions.end(), in_install_anywhere)) {
            status = Status::moved;
        } else if (installed != install_by_path.end()) {
            status = Status::changed;
        }

        uint64_t size = 0;
        for (const ManifestEntry* v : versions) {
            size = std::max(size, v->size);
        }
        const std::string folder = path.substr(0, path.find('/'));
        total.add(status, size);
        by_folder[folder].add(status, size);
        by_group[groups.at(path)].add(status, size);
        if (status != Status::matched) {
            not_matched.emplace_back(status, path);
        }
    }

    std::cout << std::format("Reference: {} ({} unique files, {})\n", reference.name, total.total_count,
                             megabytes(total.total_bytes));
    std::cout << std::format("Install:   {} ({} archives, {} files)\n\n", args[1], install.archive_count,
                             install.entries.size());

    std::cout << "Reference files, by what the install has:\n";
    const char* descriptions[4] = {
        "byte-identical at the same path",
        "byte-identical, but only under another path",
        "path exists, contents differ",
        "not present",
    };
    for (int s = 0; s < 4; ++s) {
        std::cout << std::format("  {:<8} {:>7} files {:>7}  {:>12} {:>7}  {}\n", status_name(Status(s)),
                                 total.count[s], percent(total.count[s], total.total_count),
                                 megabytes(total.bytes[s]), percent(total.bytes[s], total.total_bytes),
                                 descriptions[s]);
    }

    std::cout << "\nBy content group (matched / total files):\n";
    for (const auto& [group, tally] : by_group) {
        const uint64_t matched = tally.count[int(Status::matched)];
        std::cout << std::format("  {:<24} {:>7} / {:<7} {:>7}\n", group, matched, tally.total_count,
                                 percent(matched, tally.total_count));
    }

    std::cout << "\nBy top-level folder (matched / total files):\n";
    for (const auto& [folder, tally] : by_folder) {
        const uint64_t matched = tally.count[int(Status::matched)];
        std::cout << std::format("  {:<24} {:>7} / {:<7} {:>7}\n", folder, matched, tally.total_count,
                                 percent(matched, tally.total_count));
    }

    std::cout << std::format("\nInstall files not in the reference (other work or later patches): {} files, {}\n",
                             other_count, megabytes(other_bytes));

    const std::string missing_path = option(args, "--missing");
    if (!missing_path.empty()) {
        std::ofstream missing(missing_path, std::ios::binary);
        for (const auto& [status, path] : not_matched) {
            missing << status_name(status) << '\t' << path << '\n';
        }
        std::cout << std::format("Wrote {} unmatched paths to {}\n", not_matched.size(), missing_path);
    }
    return install.errors.empty() ? 0 : 1;
}

// How much of a reference the sources in a .sources file supply as SOE
// originals: per content group, the paths whose loaded copy (the reference's
// highest-priority one) is among the sources, byte for byte. Prints a
// "group <name> <found> <total>" line per group for the launcher. Exit code 3
// if any "base" file is missing (the game's core needs all of them).
int cmd_verify(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    const SourcesFile sources = read_sources_file(args[0]);
    std::ifstream manifest_file(sources.manifest, std::ios::binary);
    if (!manifest_file) {
        std::cerr << "cannot open " << sources.manifest.string() << "\n";
        return 1;
    }
    const Manifest reference = read_manifest(manifest_file);
    const auto copies = reference_copies(reference);
    const std::map<std::string, std::string> groups = path_content_groups(reference);

    std::unordered_set<std::string> found;
    for (const auto& dir : sources.sources) {
        if (!std::filesystem::is_directory(dir)) {
            std::cerr << "warning: no folder " << dir.string() << "\n";
            continue;
        }
        const ScanResult scan = scan_tre_directory(dir, std::cerr);
        print_errors(scan.errors);
        for (const ManifestEntry& entry : scan.entries) {
            const auto copy = copies.find(entry.path);
            if (copy != copies.end() && copy->second.sha256 == entry.sha256) {
                found.insert(entry.path);
            }
        }
    }

    std::map<std::string, std::pair<uint64_t, uint64_t>> by_group;  // found, total
    std::vector<std::pair<std::string, std::string>> missing;
    for (const auto& [path, group] : groups) {
        auto& [have, total] = by_group[group];
        ++total;
        if (found.contains(path)) {
            ++have;
        } else {
            missing.emplace_back(group, path);
        }
    }
    for (const auto& [group, counts] : by_group) {
        std::cout << std::format("group {} {} {}\n", group, counts.first, counts.second);
    }
    const std::string missing_path = option(args, "--missing");
    if (!missing_path.empty()) {
        std::ofstream out(missing_path, std::ios::binary);
        for (const auto& [group, path] : missing) {
            out << group << '\t' << path << '\n';
        }
    }
    const bool base_complete = std::none_of(missing.begin(), missing.end(),
                                            [](const auto& m) { return m.first == "base"; });
    std::cout << std::format("verified {} of {} reference files; core (base) {}\n", found.size(), groups.size(),
                             base_complete ? "complete" : "INCOMPLETE");
    return base_complete ? 0 : 3;
}

int cmd_groups(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    std::ifstream manifest_file(args[0], std::ios::binary);
    if (!manifest_file) {
        std::cerr << "cannot open " << args[0] << "\n";
        return 1;
    }
    const Manifest manifest = read_manifest(manifest_file);
    const std::map<std::string, std::string> groups = path_content_groups(manifest);

    const std::string list_group = option(args, "--list");
    if (!list_group.empty()) {
        for (const auto& [path, group] : groups) {
            if (group == list_group) {
                std::cout << path << "\n";
            }
        }
        return 0;
    }

    std::map<std::string, uint64_t> largest_size;
    for (const ManifestEntry& entry : manifest.entries) {
        largest_size[entry.path] = std::max(largest_size[entry.path], entry.size);
    }
    std::map<std::string, std::pair<uint64_t, uint64_t>> totals;  // group -> (files, bytes)
    for (const auto& [path, group] : groups) {
        totals[group].first += 1;
        totals[group].second += largest_size[path];
    }

    std::cout << std::format("{} ({} unique files)\n", manifest.name, groups.size());
    for (const auto& [group, total] : totals) {
        std::cout << std::format("  {:<10} {:>7} files {:>7}  {:>12}\n", group, total.first,
                                 percent(total.first, groups.size()), megabytes(total.second));
    }
    return 0;
}

std::string extension_of(const std::string& path) {
    const size_t slash = path.rfind('/');
    const size_t dot = path.rfind('.');
    return dot == std::string::npos || (slash != std::string::npos && dot < slash) ? "(none)" : path.substr(dot);
}

// `full`: every byte of each chunk (up to 4 KB) instead of the first 16.
void print_iff_tree(const std::vector<IffNode>& nodes, int depth, bool full = false) {
    for (const IffNode& node : nodes) {
        const std::string indent(size_t(depth) * 2, ' ');
        if (node.form) {
            std::cout << indent << "FORM " << node.tag << "\n";
            print_iff_tree(node.children, depth + 1, full);
            continue;
        }
        std::string preview;
        const size_t shown = full ? 4096 : 16;
        for (size_t i = 0; i < node.data.size() && i < shown; ++i) {
            preview += std::format("{:02x} ", node.data[i]);
        }
        // And as text, where it's mostly text (template parameters, file names).
        std::string text;
        size_t printable = 0;
        for (size_t i = 0; i < node.data.size() && i < 96; ++i) {
            const uint8_t c = node.data[i];
            printable += c >= 32 && c < 127;
            text += c >= 32 && c < 127 ? char(c) : '.';
        }
        const bool show_text = !text.empty() && printable * 2 >= text.size();
        std::cout << std::format("{}{} {:>8}  {}{}{}{}\n", indent, node.tag, node.data.size(), preview,
                                 node.data.size() > shown ? "..." : "", show_text ? "  " : "", show_text ? text : "");
    }
}

int cmd_iff(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    if (std::filesystem::is_directory(args[0])) {
        TreLibrary library(args[0]);
        print_iff_tree(parse_iff(library.read(normalize_path(args[1]))), 0,
                       std::find(args.begin(), args.end(), "--full") != args.end());
        return 0;
    }
    TreArchive tre(args[0]);
    const std::string wanted = normalize_path(args[1]);
    for (const TreEntry& entry : tre.entries()) {
        if (normalize_path(entry.path) == wanted) {
            const std::vector<uint8_t> data = tre.read(entry);
            print_iff_tree(parse_iff(data), 0);
            return 0;
        }
    }
    std::cerr << "not found in archive: " << args[1] << "\n";
    return 1;
}

struct ExtensionStats {
    uint64_t files = 0;
    uint64_t iff = 0;
    uint64_t failed = 0;
    uint64_t multiple_roots = 0;
    std::map<std::string, uint64_t> root_forms;
};

int cmd_iff_check(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    std::mutex mutex;
    std::map<std::string, ExtensionStats> by_extension;
    std::vector<std::string> parse_failures;

    const auto archives = find_tre_archives(args[0]);
    const TreVisitResult visit = visit_tre_archives(
        archives, args[0], std::cerr,
        [&](size_t, const std::string& archive_name, const TreEntry& entry, const std::vector<uint8_t>& data) {
            const std::string path = normalize_path(entry.path);
            const bool iff = looks_like_iff(data);
            std::string failure;
            std::vector<IffNode> roots;
            if (iff) {
                try {
                    roots = parse_iff(data);
                } catch (const std::exception& e) {
                    failure = std::string(e.what()) + " [" + archive_name + ": " + path + "]";
                }
            }

            std::lock_guard lock(mutex);
            ExtensionStats& stats = by_extension[extension_of(path)];
            stats.files += 1;
            if (!iff) {
                return;
            }
            stats.iff += 1;
            if (!failure.empty()) {
                stats.failed += 1;
                parse_failures.push_back(std::move(failure));
                return;
            }
            stats.multiple_roots += roots.size() > 1 ? 1 : 0;
            stats.root_forms[roots.front().tag] += 1;
        });
    print_errors(visit.errors);

    std::vector<std::pair<std::string, ExtensionStats>> rows(by_extension.begin(), by_extension.end());
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second.files > b.second.files; });

    uint64_t total_iff = 0;
    uint64_t total_failed = 0;
    std::cout << std::format("{:<10} {:>8} {:>8} {:>7} {:>6}  {}\n", "extension", "files", "iff", "failed", "multi",
                             "root forms");
    for (const auto& [extension, stats] : rows) {
        std::string forms;
        for (const auto& [form_name, count] : stats.root_forms) {
            forms += std::format("{}({}) ", form_name, count);
            if (forms.size() > 60) {
                forms += "...";
                break;
            }
        }
        std::cout << std::format("{:<10} {:>8} {:>8} {:>7} {:>6}  {}\n", extension, stats.files, stats.iff,
                                 stats.failed, stats.multiple_roots, forms);
        total_iff += stats.iff;
        total_failed += stats.failed;
    }
    std::cout << std::format("\n{} IFF files parsed, {} failed\n", total_iff, total_failed);
    for (size_t i = 0; i < parse_failures.size() && i < 20; ++i) {
        std::cout << "  " << parse_failures[i] << "\n";
    }
    return total_failed == 0 && visit.errors.empty() ? 0 : 1;
}

// Battlefront II's saber banks whole, for melee and lightsabers
// (docs/JEDI.md): human_sabre (all.lvl), human_doublesabre (jed.lvl) and
// Vader's (imp.lvl: two-handed weapons' heavier swings), each clip named by
// hashing what the side files' combos play (bf2::saber_clip_candidates), on
// its bank's own skeleton (Vader's is taller), to retarget onto a body:
// export-species' and export-character's --bf2-sabre (<name>_melee.gltf).
struct SaberBank {
    bf2::AnimationSkeleton skeleton;
    std::vector<std::pair<std::string, bf2::Animation>> clips;
};

std::vector<SaberBank> load_saber_banks(const std::string& lvl_pc) {
    std::vector<SaberBank> banks;
    auto load = [](const std::filesystem::path& path) {
        std::ifstream f(path, std::ios::binary);
        if (!f) {
            throw std::runtime_error("cannot open " + path.string());
        }
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
    };
    std::set<std::string> combo_clips;
    for (const char* side : {"all", "imp", "rep", "cis", "jed"}) {
        const std::vector<uint8_t> lvl = load(std::filesystem::path(lvl_pc) / "side" / (std::string(side) + ".lvl"));
        for (const bf2::SideCombo& combo : bf2::read_side_combos(bf2::parse_ucfb(lvl))) {
            const std::set<std::string> c = bf2::combo_clips(combo.tree);
            combo_clips.insert(c.begin(), c.end());
        }
    }
    for (const auto& [side, bank] : {std::pair{"all", "human_sabre"}, std::pair{"jed", "human_doublesabre"},
                                     std::pair{"imp", "vader"}}) {
        const std::vector<uint8_t> lvl = load(std::filesystem::path(lvl_pc) / "side" / (std::string(side) + ".lvl"));
        const bf2::UcfbNode root = bf2::parse_ucfb(lvl);
        const bf2::UcfbNode* zaf = bf2::find_named_chunk(root, "zaf_", bank);
        const bf2::UcfbNode* zaa = bf2::find_named_chunk(root, "zaa_", bank);
        if (!zaf || !zaf->child("BIN_") || !zaa || !zaa->child("BIN_")) {
            throw std::runtime_error(std::string("no saber bank ") + bank + " in side/" + side + ".lvl");
        }
        std::map<uint32_t, std::string> names;
        for (const std::string& name : bf2::saber_clip_candidates(bank, combo_clips)) {
            names.emplace(bf2::name_hash(name), name);
        }
        SaberBank sb;
        sb.skeleton = bf2::parse_animation_skeleton(zaf->child("BIN_")->data);
        for (bf2::Animation& a : bf2::parse_animation_bank(zaa->child("BIN_")->data)) {
            if (const auto it = names.find(a.name_hash); it != names.end()) {
                sb.clips.emplace_back(it->second, std::move(a));
            }
        }
        std::cerr << std::format("saber bank {}: {} clips\n", bank, sb.clips.size());
        banks.push_back(std::move(sb));
    }
    return banks;
}

int cmd_export_character(const std::vector<std::string>& args) {
    CharacterExport request;
    request.name = option(args, "--name");
    request.appearances = options(args, "--sat");
    request.weapon_lod = option(args, "--weapon");
    const std::string from_template = option(args, "--template");
    if (args.size() < 2 || (request.appearances.empty() && from_template.empty())) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    // A person by their object template: its appearance (a body), and what
    // its client data file says it wears.
    if (!from_template.empty()) {
        ObjectTemplates templates(library);
        const SharedObjectTemplate& look = templates.shared(from_template);
        if (look.appearance.empty() || !look.appearance.ends_with(".sat")) {
            std::cerr << from_template << " has no skeletal appearance (" << look.appearance << ")\n";
            return 1;
        }
        request.appearances.insert(request.appearances.begin(), look.appearance);
        if (!look.client_data.empty() && library.contains(look.client_data)) {
            for (const std::string& mesh : client_data_wearables(library.read(look.client_data))) {
                request.meshes.push_back(mesh);
            }
        }
        if (request.name.empty()) {
            request.name = std::filesystem::path(from_template).stem().string();
            if (request.name.starts_with("shared_")) {
                request.name = request.name.substr(7);
            }
        }
    }
    if (request.name.empty()) {
        std::cerr << usage;
        return 2;
    }

    const std::string bf2_lvl = option(args, "--bf2-lvl");
    const std::vector<std::string> anim_names = options(args, "--anim");
    if (!bf2_lvl.empty() && !anim_names.empty()) {
        // Clips from any of the banks (human_0 has standing and crouching,
        // human_1 the dive roll, jumps and landings); the first's skeleton.
        const std::vector<std::string> banks = options(args, "--bf2-bank");
        std::ifstream lvl_file(bf2_lvl, std::ios::binary);
        if (!lvl_file || banks.empty()) {
            std::cerr << "cannot open " << bf2_lvl << " (or no --bf2-bank)\n";
            return 1;
        }
        const std::vector<uint8_t> lvl(std::istreambuf_iterator<char>(lvl_file), {});
        const bf2::UcfbNode root = bf2::parse_ucfb(lvl);
        std::optional<bf2::AnimationSkeleton> bf2_skeleton;
        std::vector<bf2::Animation> bank_animations;
        for (const std::string& bank : banks) {
            const bf2::UcfbNode* zaf = bf2::find_named_chunk(root, "zaf_", bank);
            const bf2::UcfbNode* zaa = bf2::find_named_chunk(root, "zaa_", bank);
            if (!zaa || !zaa->child("BIN_") || (!bf2_skeleton && (!zaf || !zaf->child("BIN_")))) {
                std::cerr << "no animation bank '" << bank << "' in " << bf2_lvl << "\n";
                return 1;
            }
            if (!bf2_skeleton) {
                bf2_skeleton = bf2::parse_animation_skeleton(zaf->child("BIN_")->data);
            }
            for (bf2::Animation& animation : bf2::parse_animation_bank(zaa->child("BIN_")->data)) {
                bank_animations.push_back(std::move(animation));
            }
        }
        const Skeleton skeleton = load_appearance_skeleton(library, request.appearances.front());
        for (const std::string& anim_name : anim_names) {
            const auto it = std::find_if(bank_animations.begin(), bank_animations.end(),
                                         [&](const bf2::Animation& a) { return a.name_hash == bf2::name_hash(anim_name); });
            if (it == bank_animations.end()) {
                std::cerr << "no animation '" << anim_name << "' in the banks given\n";
                return 1;
            }
            request.clips.push_back(
                retarget::retarget_animation(skeleton, *bf2_skeleton, *it, retarget::mapping_for(skeleton), anim_name));
        }
    }

    // Galaxies' own animations (.ans), named by their file's stem, turning
    // joints from their bind pose (a droid's: see sample_animation).
    if (const std::vector<std::string> ans = options(args, "--swg-anim"); !ans.empty()) {
        const Skeleton skeleton = load_appearance_skeleton(library, request.appearances.front());
        for (const std::string& path : ans) {
            const KeyframeAnimation animation = parse_keyframe_animation(library.read(normalize_path(path)));
            request.clips.push_back(
                sample_animation(animation, skeleton, std::filesystem::path(path).stem().string(), true));
        }
    }
    // --body-clips: the clips every species gets (galaxies_body_clips:
    // dancing, music, swimming, empty-handed, melee), and with --clips-from
    // an ini's Animation lines (actions'), those the skeleton plays: a
    // humanoid in armor (the stormtrooper bodysuit) dances as anyone does.
    // A body of its own skeleton (the battle droid's) takes them from the
    // human's, retargeted (retarget::retarget_galaxies).
    if (std::find(args.begin(), args.end(), "--body-clips") != args.end()) {
        std::vector<std::string> clips = galaxies_body_clips();
        if (const std::string clips_from = option(args, "--clips-from"); !clips_from.empty()) {
            add_clips_from_ini(clips, clips_from);
        }
        const Skeleton skeleton = load_appearance_skeleton(library, request.appearances.front());
        const bool humanoid = skeleton.find("spine1") >= 0 && skeleton.find("lClav") >= 0;
        const Skeleton human = humanoid ? Skeleton{} : load_appearance_skeleton(library, "appearance/hum_m.sat");
        for (const std::string& stem : clips) {
            const std::string ans = "appearance/animation/" + stem + ".ans";
            if (!library.contains(ans)) {
                continue;
            }
            const KeyframeAnimation animation = parse_keyframe_animation(library.read(ans));
            request.clips.push_back(humanoid ? sample_animation(animation, skeleton, stem)
                                             : retarget::retarget_galaxies(skeleton, human,
                                                                           sample_animation(animation, human, stem)));
        }
    }
    // --humanoid-names: the skeleton's joints exported under the humanoid's
    // names (the game finds a body's head, spine and arms by them).
    if (std::find(args.begin(), args.end(), "--humanoid-names") != args.end()) {
        request.joint_names =
            retarget::humanoid_joint_names(load_appearance_skeleton(library, request.appearances.front()));
    }

    export_character(library, request, args[1], std::cerr);
    std::cerr << "wrote " << (std::filesystem::path(args[1]) / (request.name + ".gltf")).string() << "\n";
    // --bf2-sabre: Battlefront II's saber banks retargeted onto it, in a file
    // of their own beside it (<name>_melee.gltf), as a species has them: a
    // player in this bodysuit fights with the melee combos everyone does
    // (game/rendering/emote_clips.gd loads it the first time it's needed).
    if (const std::string lvl_pc = option(args, "--bf2-sabre"); !lvl_pc.empty()) {
        const Skeleton skeleton = load_appearance_skeleton(library, request.appearances.front());
        const std::vector<retarget::BoneMapping> mapping = retarget::mapping_for(skeleton);
        CharacterExport melee;
        melee.name = request.name + "_melee";
        melee.appearances = {request.appearances.front()};
        melee.export_appearance_meshes = false;
        melee.joint_names = request.joint_names;
        for (const SaberBank& sb : load_saber_banks(lvl_pc)) {
            for (const auto& [clip_name, a] : sb.clips) {
                melee.clips.push_back(retarget::retarget_animation(skeleton, sb.skeleton, a, mapping, clip_name));
            }
        }
        std::ostringstream melee_log;
        export_character(library, melee, args[1], melee_log);
        std::cerr << "wrote " << (std::filesystem::path(args[1]) / (melee.name + ".gltf")).string() << " ("
                  << melee.clips.size() << " clips)\n";
    }
    return 0;
}

// Shaded relief for eyeballing a bake: tinted sand to rock by height, or,
// with `terrain`, by each sample's ground texture family (its map color).
// The ground preview's colors: each texture family's (by id) look, its first
// texture's average color (the families' own map colors are the terrain
// editor's, mostly its default yellow), and where water stands, the water's.
struct PreviewLook {
    std::map<int32_t, std::array<float, 3>> tints;
    std::vector<WaterTable> water;
};

std::array<float, 3> average_color(const ImageRgba& image) {
    double sum[3] = {0, 0, 0};
    const size_t count = image.pixels.size() / 4;
    for (size_t i = 0; i < count; ++i) {
        for (int ch = 0; ch < 3; ++ch) {
            sum[ch] += image.pixels[i * 4 + size_t(ch)];
        }
    }
    std::array<float, 3> out{0.3f, 0.3f, 0.3f};
    if (count > 0) {
        for (int ch = 0; ch < 3; ++ch) {
            out[size_t(ch)] = float(sum[ch] / double(count) / 255.0);
        }
    }
    return out;
}

bool in_outline(const std::vector<std::array<double, 2>>& outline, double x, double z) {
    bool inside = false;
    for (size_t i = 0, j = outline.size() - 1; i < outline.size(); j = i++) {
        const auto& a = outline[i];
        const auto& b = outline[j];
        if ((a[1] > z) != (b[1] > z) && x < a[0] + (z - a[1]) * (b[0] - a[0]) / (b[1] - a[1])) {
            inside = !inside;
        }
    }
    return inside;
}

ImageRgba hillshade(const TerrainGrid& grid, const ProceduralTerrain* terrain = nullptr,
                    const PreviewLook* look = nullptr) {
    const auto [lo_it, hi_it] = std::minmax_element(grid.heights.begin(), grid.heights.end());
    const float lo = *lo_it, range = std::max(*hi_it - *lo_it, 1.0f);
    const Vec3 light = normalized(Vec3{-1, 2, -1});
    const int step = grid.samples > 2048 ? std::max(1, (grid.samples - 1) / 1024) : 1;
    const int out_samples = (grid.samples - 1) / step + 1;
    ImageRgba image{uint32_t(out_samples), uint32_t(out_samples), {}};
    image.pixels.resize(size_t(out_samples) * size_t(out_samples) * 4);
    for (int out_row = 0; out_row < out_samples; ++out_row) {
        const int row = out_row * step;
        for (int out_col = 0; out_col < out_samples; ++out_col) {
            const int column = out_col * step;
            const int c0 = std::max(column - step, 0), c1 = std::min(column + step, grid.samples - 1);
            const int r0 = std::max(row - step, 0), r1 = std::min(row + step, grid.samples - 1);
            const float dx = (grid.at(c1, row) - grid.at(c0, row)) / float((c1 - c0) * grid.spacing);
            const float dz = (grid.at(column, r1) - grid.at(column, r0)) / float((r1 - r0) * grid.spacing);
            const float shade = std::clamp(dot(normalized(Vec3{-dx, 1, -dz}), light), 0.15f, 1.0f);
            const float t = (grid.at(column, row) - lo) / range;
            float base[3] = {0.85f - 0.3f * t, 0.72f - 0.3f * t, 0.5f - 0.15f * t};
            if (terrain) {
                const int32_t id = grid.shaders[grid.index(column, row)];
                const ShaderFamily* family = terrain->family(id);
                const auto tint = look ? look->tints.find(id) : decltype(look->tints)::const_iterator{};
                for (int ch = 0; ch < 3; ++ch) {
                    base[ch] = look && tint != look->tints.end() ? tint->second[size_t(ch)]
                               : family                         ? family->color[size_t(ch)] / 255.0f
                                                                : 0.3f;
                }
            }
            if (look) {
                // Under water (the highest table holding the point, over the ground): blue.
                const double x = grid.origin_x + column * grid.spacing, z = grid.origin_z + row * grid.spacing;
                double surface = -1e30;
                for (const WaterTable& t : look->water) {
                    if (t.height > surface && in_outline(t.outline, x, z)) {
                        surface = t.height;
                    }
                }
                if (grid.at(column, row) < surface) {
                    const float depth = std::clamp(float(surface - grid.at(column, row)) / 20.0f, 0.0f, 1.0f);
                    const float water[3] = {0.22f - 0.1f * depth, 0.42f - 0.12f * depth, 0.55f - 0.1f * depth};
                    for (int ch = 0; ch < 3; ++ch) {
                        base[ch] = water[ch] / std::max(shade, 0.15f) * 0.8f;
                    }
                }
            }
            // Image rows run top to bottom; put +Z (north) at the top.
            uint8_t* p = &image.pixels[(size_t(out_samples - 1 - out_row) * size_t(out_samples) + size_t(out_col)) * 4];
            for (int ch = 0; ch < 3; ++ch) {
                p[ch] = uint8_t(std::clamp(base[ch] * shade * 255.0f, 0.0f, 255.0f));
            }
            p[3] = 255;
        }
    }
    return image;
}

// Writes a terrain's water tables to <prefix>.water (none: no file), as
// core::load_bake reads them: a line per table, its name (spaces as '_'),
// surface height, point count, then the outline's x z pairs in game space
// (x = -Galaxies x). Returns how many.
size_t write_water(TreLibrary& library, const ProceduralTerrain& terrain, const std::string& trn,
                   const std::filesystem::path& prefix) {
    const std::vector<WaterTable> tables = terrain.water_tables();
    const std::filesystem::path path = prefix.string() + ".water";
    if (tables.empty()) {
        std::filesystem::remove(path);
        return 0;
    }
    std::ofstream out(path, std::ios::binary);
    out << "# water tables from " << trn
        << ": name height count, then x z pairs (game space: x = -Galaxies x), then its texture and meters per repeat\n";
    // Each look's texture (its shader's main texture), as PNG beside the bake.
    std::map<std::string, std::string> textures;  // shader -> png
    const std::filesystem::path texture_dir = prefix.string() + "_textures";
    for (const WaterTable& t : tables) {
        if (t.shader.empty() || textures.contains(t.shader)) {
            continue;
        }
        textures[t.shader] = "";
        try {
            const std::string texture = shader_main_texture(library.read("shader/" + t.shader + ".sht"));
            if (!texture.empty()) {
                std::filesystem::create_directories(texture_dir);
                const std::string png = std::filesystem::path(texture).stem().string() + ".png";
                write_png(texture_dir / png, decode_dds(library.read(texture)));
                textures[t.shader] = png;
            }
        } catch (const std::exception& e) {
            std::cerr << "  warning: water shader " << t.shader << ": " << e.what() << "\n";
        }
    }
    for (const WaterTable& t : tables) {
        std::string name = t.name.empty() ? "water" : t.name;
        std::replace(name.begin(), name.end(), ' ', '_');
        out << name << ' ' << std::format("{:g}", t.height) << ' ' << t.outline.size();
        for (const auto& p : t.outline) {
            out << ' ' << std::format("{:g} {:g}", p[0] == 0 ? 0.0 : -p[0], p[1]);
        }
        const auto texture = textures.find(t.shader);
        if (texture != textures.end() && !texture->second.empty()) {
            out << ' ' << texture->second << ' ' << std::format("{:g}", t.shader_size);
        }
        out << '\n';
    }
    return tables.size();
}

// Redraws a bake's <prefix>_ground_preview.png (the game's minimap) from
// the bake as it is (its .r32, .shaders and .json; a hand-edited .r32 too),
// tinted by its ground textures' colors, its water blue, as bake-terrain now
// draws it.
int cmd_ground_preview(const std::vector<std::string>& args) {
    const std::string trn = option(args, "--trn");
    if (args.size() < 2 || trn.empty()) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    const ProceduralTerrain terrain = parse_procedural_terrain(library.read(trn));
    const std::filesystem::path prefix = args[1];
    const core::Heightfield field = core::load_bake(prefix);
    TerrainGrid grid;
    grid.samples = field.samples();
    grid.spacing = field.spacing();
    grid.origin_x = field.origin_x();
    grid.origin_z = field.origin_z();
    grid.heights = field.heights();
    std::ifstream shader_file(prefix.string() + ".shaders", std::ios::binary);
    const std::vector<uint8_t> indices(std::istreambuf_iterator<char>(shader_file), {});
    grid.shaders.assign(grid.heights.size(), -1);
    for (size_t i = 0; i < grid.shaders.size() && i < indices.size(); ++i) {
        if (indices[i] < terrain.shader_families.size()) {
            grid.shaders[i] = terrain.shader_families[indices[i]].id;
        }
    }
    PreviewLook look;
    look.water = terrain.water_tables();
    for (const ShaderFamily& family : terrain.shader_families) {
        for (const ShaderFamily::Child& child : family.children) {
            try {
                const std::string texture = shader_main_texture(library.read("shader/" + child.shader + ".sht"));
                if (!texture.empty()) {
                    look.tints[family.id] = average_color(decode_dds(library.read(texture)));
                    break;
                }
            } catch (const std::exception&) {
            }
        }
    }
    write_png(prefix.string() + "_ground_preview.png", hillshade(grid, &terrain, &look));
    std::cerr << std::format("{} families tinted, {} water tables; wrote {}_ground_preview.png\n", look.tints.size(),
                             look.water.size(), prefix.string());
    return 0;
}

int cmd_export_water(const std::vector<std::string>& args) {
    const std::string trn = option(args, "--trn");
    if (args.size() < 2 || trn.empty()) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    const ProceduralTerrain terrain = parse_procedural_terrain(library.read(trn));
    const std::filesystem::path prefix = args[1];
    std::filesystem::create_directories(prefix.parent_path());
    const size_t count = write_water(library, terrain, trn, prefix);
    for (const WaterTable& t : terrain.water_tables()) {
        double x0 = 1e30, x1 = -1e30, z0 = 1e30, z1 = -1e30;
        for (const auto& p : t.outline) {
            x0 = std::min(x0, p[0]), x1 = std::max(x1, p[0]), z0 = std::min(z0, p[1]), z1 = std::max(z1, p[1]);
        }
        std::cerr << std::format("  {:>7.1f} m  {:<36} x {:.0f}..{:.0f}  z {:.0f}..{:.0f}  {}\n", t.height, t.name, x0,
                                 x1, z0, z1, t.shader);
    }
    std::cerr << std::format("{} water table(s) -> {}.water\n", count, prefix.string());
    return 0;
}

// Galaxies' lake villages stand in lakes whose basins the .trn shapes with
// fractal noise, which bake_terrain only approximates (terrain.h), so the bake
// leaves ground 10-20 m above the water where the villages' posts should
// stand in it. Lowers the ground under every lake-village object placed below
// 3 m (posts' feet near -9 m, decks and huts on stilts near 1 m) to a bed
// under it, blending back into the bake over 14 m; the planet's global water
// at 0 m then fills the basin.
size_t carve_lake_beds(TerrainGrid& grid, const std::vector<SnapshotNode>& nodes) {
    constexpr double disc = 11, blend = 14;
    size_t carved = 0;
    for (const SnapshotNode& node : nodes) {
        if (node.parent_id != 0 || node.position.y >= 3.0 || node.template_name.find("lake_") == std::string::npos ||
            node.template_name.find("object/building/") == std::string::npos) {
            continue;
        }
        const double x = node.position.x, z = node.position.z;
        const float bed = node.position.y < -3 ? std::min(-9.5f, node.position.y - 0.5f) : -5.0f;
        const double reach = disc + blend;
        const int c0 = std::max(0, int(std::floor((x - reach - grid.origin_x) / grid.spacing)));
        const int c1 = std::min(grid.samples - 1, int(std::ceil((x + reach - grid.origin_x) / grid.spacing)));
        const int r0 = std::max(0, int(std::floor((z - reach - grid.origin_z) / grid.spacing)));
        const int r1 = std::min(grid.samples - 1, int(std::ceil((z + reach - grid.origin_z) / grid.spacing)));
        if (c0 > c1 || r0 > r1) {
            continue;
        }
        for (int row = r0; row <= r1; ++row) {
            for (int column = c0; column <= c1; ++column) {
                const double d = std::hypot(grid.origin_x + column * grid.spacing - x,
                                            grid.origin_z + row * grid.spacing - z);
                double w = std::clamp((reach - d) / blend, 0.0, 1.0);
                w = w * w * (3 - 2 * w);
                float& h = grid.heights[grid.index(column, row)];
                h = std::min(h, float(h * (1 - w) + std::min(h, bed) * w));
            }
        }
        ++carved;
    }
    return carved;
}

// What the snapshot's placed objects say of Galaxies' ground, for
// fit_to_objects (swg/terrain.h): the world's objects in the grid, but for
// those that don't stand on it (effects, waterfalls, sounds, cave walls,
// wreckage and rocks set into it, lake villages' stilts) and spans (bridges,
// walkways), which carry their walked decks instead (SWG space).
std::vector<GroundMark> ground_marks(TreLibrary& library, const std::vector<SnapshotNode>& nodes,
                                     const TerrainGrid& grid) {
    static const char* const off_ground[] = {"particle", "waterfall", "sound", "cave", "debris", "wreck",
                                             "/terrain/", "rock", "lake_", "skeleton"};
    const double far_x = grid.origin_x + grid.spacing * (grid.samples - 1);
    const double far_z = grid.origin_z + grid.spacing * (grid.samples - 1);
    ObjectTemplates templates(library);
    AppearanceCollisions collisions(library);
    std::map<std::string, std::vector<std::array<Vec3, 3>>> decks;  // appearance -> floor, glTF space
    std::vector<GroundMark> marks;
    for (const SnapshotNode& node : nodes) {
        if (node.parent_id != 0 || node.position.x < grid.origin_x || node.position.x > far_x ||
            node.position.z < grid.origin_z || node.position.z > far_z) {
            continue;
        }
        const std::string& name = node.template_name;
        if (std::any_of(std::begin(off_ground), std::end(off_ground),
                        [&](const char* part) { return name.find(part) != std::string::npos; })) {
            continue;
        }
        GroundMark mark{node.position.x, node.position.z, node.position.y, {}};
        if (name.find("bridge") != std::string::npos || name.find("walkway") != std::string::npos) {
            std::string appearance;
            try {
                appearance = templates.shared(name).appearance;
            } catch (const std::exception&) {
            }
            if (appearance.empty()) continue;
            auto deck = decks.find(appearance);
            if (deck == decks.end()) {
                std::vector<std::array<Vec3, 3>> floors;
                try {
                    floors = collisions.load(appearance).floors;
                } catch (const std::exception&) {
                }
                deck = decks.emplace(appearance, std::move(floors)).first;
            }
            if (deck->second.empty()) continue;  // nothing walked on: it tells nothing
            const Quat q = normalized(node.rotation);
            for (const auto& t : deck->second) {
                std::array<std::array<double, 3>, 3> placed;
                for (int k = 0; k < 3; ++k) {
                    const Vec3 v = rotate(q, Vec3{-t[k].x, t[k].y, t[k].z}) + node.position;  // glTF to SWG: X mirrored
                    placed[k] = {v.x, v.y, v.z};
                }
                mark.deck.push_back(placed);
            }
        }
        marks.push_back(std::move(mark));
    }
    return marks;
}

// The [trail]s in hub files (a town's, a Legacy site's): Points = x z[ y],
// x z[ y], ... (Galaxies x z; y pins its height there), Width, and
// optionally Bank (degrees) and Reach (meters): how steep and how far out
// the land beside it is banked (default 35, 60), Flora = no (nothing
// grows on its bed: export-flora) and Cut = no (it only raises the ground).
std::vector<TerrainTrail> read_trails(const std::vector<std::string>& trail_files) {
    std::vector<TerrainTrail> trails;
    for (const std::string& trails_path : trail_files) {
        const swbfo::core::Ini sites = swbfo::core::Ini::load(trails_path);
        for (const swbfo::core::Ini::Section& section : sites.sections()) {
            if (section.name != "trail") continue;
            TerrainTrail trail;
            std::istringstream points(section.get("Points").value_or(""));
            std::string point;
            while (std::getline(points, point, ',')) {
                std::istringstream fields(point);
                std::array<double, 3> p{0, 0, std::numeric_limits<double>::quiet_NaN()};
                if (!(fields >> p[0] >> p[1])) {
                    throw std::runtime_error(trails_path + ": a [trail]'s Points are x z[ y], comma-separated");
                }
                if (double y = 0; fields >> y) p[2] = y;
                trail.points.push_back(p);
            }
            if (const auto width = section.get("Width")) trail.width = std::stod(*width);
            if (const auto bank = section.get("Bank")) trail.bank_degrees = std::stod(*bank);
            if (const auto reach = section.get("Reach")) trail.reach = std::stod(*reach);
            if (const auto flora = section.get("Flora")) trail.flora = *flora != "no";
            if (const auto cut = section.get("Cut")) trail.cut = *cut != "no";
            if (trail.points.size() < 2) {
                throw std::runtime_error(trails_path + ": a [trail] needs two Points or more");
            }
            trails.push_back(std::move(trail));
        }
    }
    return trails;
}

// A placed object's ground pad (GroundPad, swg/terrain.h): its terrain
// layer's levelling areas, where it stands, turned as it's turned. The layer
// is `layer` if given ("none": no pad), else its template's. Empty areas if
// it has no layer, or a layer that levels nothing. Throws if a layer named
// by `layer` isn't there.
GroundPad ground_pad(TreLibrary& library, ObjectTemplates& templates,
                     std::map<std::string, std::vector<GroundPad::Area>>& layers, const std::string& template_name,
                     double x, double z, double height, Quat rotation, const std::string& named_layer = {}) {
    GroundPad pad;
    pad.name = template_name;
    pad.x = x, pad.z = z, pad.height = height;
    // Its own axes in the world, laid flat (a pad is level whatever its tilt).
    const Vec3 ax = rotate(rotation, Vec3{1, 0, 0}), az = rotate(rotation, Vec3{0, 0, 1});
    const double lx = std::hypot(ax.x, ax.z), lz = std::hypot(az.x, az.z);
    if (lx > 1e-6 && lz > 1e-6) {
        pad.x_axis_x = ax.x / lx, pad.x_axis_z = ax.z / lx, pad.z_axis_x = az.x / lz, pad.z_axis_z = az.z / lz;
    }
    std::string layer = named_layer;
    if (layer == "none") return pad;
    if (layer.empty()) {
        try {
            layer = templates.shared(template_name).terrain_layer;
        } catch (const std::exception&) {
            return pad;
        }
    } else if (!library.contains(layer)) {
        throw std::runtime_error("no terrain layer " + layer + " (for " + template_name + ")");
    }
    if (layer.empty()) return pad;
    auto it = layers.find(layer);
    if (it == layers.end()) {
        std::vector<GroundPad::Area> areas;
        try {
            if (library.contains(layer)) areas = pad_areas(parse_terrain_layer_file(library.read(layer)));
        } catch (const std::exception& e) {
            std::cerr << "  warning: " << layer << ": " << e.what() << "\n";
        }
        it = layers.emplace(layer, std::move(areas)).first;
    }
    pad.areas = it->second;
    return pad;
}

// The ground pads of hub files' [place]s (Template, Position = x z in
// Galaxies space, Yaw in degrees, Height: else the ground at its Position,
// `ground(x, z)`, as export-city stands it), those whose terrain layer levels
// any ground: TerrainLayer = terrain/<name>.lay names one for a building
// whose template has none (Galaxies' servers levelled their military sheds,
// guard houses and houses with layers like these, which the client
// templates leave out), or none. Read in file order, each pad's ground after
// the ones before.
template <class Ground>
std::vector<GroundPad> place_pads(TreLibrary& library, const std::vector<std::string>& hub_files, Ground&& ground) {
    ObjectTemplates templates(library);
    std::map<std::string, std::vector<GroundPad::Area>> layers;
    std::vector<GroundPad> pads;
    for (const std::string& path : hub_files) {
        const swbfo::core::Ini hub = swbfo::core::Ini::load(path);
        for (const swbfo::core::Ini::Section& section : hub.sections()) {
            const auto template_name = section.get("Template");
            if (section.name != "place" || !template_name) continue;
            std::istringstream fields(section.get("Position").value_or(""));
            double x = 0, z = 0;
            if (!(fields >> x >> z)) throw std::runtime_error(path + ": a [place] needs Position = x z");
            const double yaw = section.number("Yaw", 0) * std::numbers::pi / 180;
            const Quat rotation{float(std::cos(yaw / 2)), 0, float(std::sin(yaw / 2)), 0};
            GroundPad pad = ground_pad(library, templates, layers, *template_name, x, z, 0, rotation,
                                       section.get("TerrainLayer").value_or(""));
            if (pad.areas.empty()) continue;
            pad.height = section.number("Height", ground(x, z));
            pad.name = std::format("{} at {} {} ({})", *template_name, x, z, path);
            pads.push_back(std::move(pad));
        }
    }
    return pads;
}

int cmd_bake_terrain(const std::vector<std::string>& args) {
    const std::string trn = option(args, "--trn");
    const auto center = std::find(args.begin(), args.end(), "--center");
    const std::string samples = option(args, "--samples"), spacing = option(args, "--spacing");
    if (args.size() < 2 || trn.empty() || center == args.end() || center + 2 >= args.end() || samples.empty() ||
        spacing.empty()) {
        std::cerr << usage;
        return 2;
    }
    const double cx = std::stod(*(center + 1)), cz = std::stod(*(center + 2));
    TreLibrary library(args[0]);
    const ProceduralTerrain terrain = parse_procedural_terrain(library.read(trn));
    std::cerr << std::format("{}: {} top-level layers, {} fractals\n", trn, terrain.layers.size(),
                             terrain.fractals.size());

    // Ramps up to building pads the stand-in noise leaves on cliffs (PadRamps, swg/terrain.h).
    PadRamps ramps;
    if (const std::string degrees = option(args, "--pad-ramps"); !degrees.empty()) {
        ramps.degrees = std::stod(degrees);
    }
    TerrainGrid grid = bake_terrain(terrain, cx, cz, std::stoi(samples), std::stod(spacing), &ramps);
    if (ramps.degrees > 0) {
        std::cerr << std::format("pad ramps ({} degrees): {} pads, {} samples moved, {} moved part way (land over {} m off)\n",
                                 ramps.degrees, ramps.pads, ramps.samples, ramps.left, ramps.full);
    }
    if (const std::string lakes = option(args, "--lake-beds"); !lakes.empty()) {
        const size_t carved = carve_lake_beds(grid, parse_world_snapshot(library.read(lakes)));
        std::cerr << std::format("lake beds carved under {} lake-village objects\n", carved);
    }
    if (const std::string fit_path = option(args, "--fit-objects"); !fit_path.empty()) {
        ObjectFit fit;
        const std::vector<GroundMark> marks = ground_marks(library, parse_world_snapshot(library.read(fit_path)), grid);
        fit_to_objects(grid, marks, fit);
        std::cerr << std::format("object fit: {} of {} objects counted, {} of {} spans ({} free ends); {} samples "
                                 "raised, {} lowered, {} raised to free ends, {} cut under and ahead of spans, "
                                 "{} ramped\n",
                                 fit.used, fit.marks, fit.spans_used, fit.spans, fit.ends, fit.raised, fit.lowered,
                                 fit.landed, fit.cut, fit.ramped);
    }
    // Trails the [trail]s in hub files name (read_trails). --trails repeats.
    if (const std::vector<std::string> trail_files = options(args, "--trails"); !trail_files.empty()) {
        const std::vector<TerrainTrail> trails = read_trails(trail_files);
        TrailLay lay;
        lay_trails(grid, trails, lay);
        std::cerr << std::format("trails: {} laid, {} samples on their beds, {} banked\n", trails.size(), lay.laid,
                                 lay.banked);
    }
    // The ground under the hub files' [place]d buildings levelled as
    // Galaxies levelled it under the ones its servers spawned (GroundPad):
    // each at its Height, else the ground at its Position, where export-city
    // stands it. --places repeats.
    if (const std::vector<std::string> place_files = options(args, "--places"); !place_files.empty()) {
        PadFlatten flatten;
        std::vector<GroundPad> pads;
        for (const std::string& file : place_files) {
            // One file at a time, so a pad's ground is read after the ones before it.
            std::vector<GroundPad> some =
                place_pads(library, {file}, [&](double x, double z) { return double(grid.sample_world(x, z)); });
            for (const GroundPad& pad : some) {
                const PadMisfit before = pad_misfit(pad, [&](double x, double z) { return grid.sample_world(x, z); });
                flatten_pads(grid, {pad}, flatten);
                std::cerr << std::format("  pad: {} at {:.2f} m (the ground had risen {:.1f} m over it, fallen "
                                         "{:.1f} m under it)\n",
                                         pad.name, pad.height, before.rise, before.drop);
            }
        }
        std::cerr << std::format("places' pads: {} laid, {} samples levelled\n", flatten.pads, flatten.samples);
    }
    // A void (Galaxies' dungeon1, where the Corvettes are: a "space"
    // environment over nothing): flat far below whatever stands in it, and
    // said so in the .json ("void": clients draw no ground there).
    const std::string void_height = option(args, "--void");
    if (!void_height.empty()) {
        std::fill(grid.heights.begin(), grid.heights.end(), float(std::stod(void_height)));
        std::cerr << std::format("a void: the ground at {} m, not drawn\n", void_height);
    }
    const auto [lo, hi] = std::minmax_element(grid.heights.begin(), grid.heights.end());

    const std::filesystem::path prefix = args[1];
    std::filesystem::create_directories(prefix.parent_path());
    std::ofstream raw(prefix.string() + ".r32", std::ios::binary);
    raw.write(reinterpret_cast<const char*>(grid.heights.data()), std::streamsize(grid.heights.size() * 4));

    // Ground textures: one byte per sample, an index into shader_families
    // (255 for none), plus each family's textures decoded to PNG.
    std::vector<uint8_t> shader_indices(grid.shaders.size(), 255);
    std::vector<size_t> family_samples(terrain.shader_families.size(), 0);
    for (size_t i = 0; i < grid.shaders.size(); ++i) {
        for (size_t f = 0; f < terrain.shader_families.size() && f < 255; ++f) {
            if (terrain.shader_families[f].id == grid.shaders[i]) {
                shader_indices[i] = uint8_t(f);
                ++family_samples[f];
            }
        }
    }
    std::ofstream shader_file(prefix.string() + ".shaders", std::ios::binary);
    shader_file.write(reinterpret_cast<const char*>(shader_indices.data()), std::streamsize(shader_indices.size()));
    const std::filesystem::path texture_dir = prefix.string() + "_textures";
    std::filesystem::create_directories(texture_dir);
    std::string families_json;
    PreviewLook look;
    look.water = terrain.water_tables();
    for (size_t f = 0; f < terrain.shader_families.size(); ++f) {
        const ShaderFamily& family = terrain.shader_families[f];
        std::string children_json;
        for (const ShaderFamily::Child& child : family.children) {
            std::string png;
            try {
                const std::string texture = shader_main_texture(library.read("shader/" + child.shader + ".sht"));
                if (!texture.empty()) {
                    png = std::filesystem::path(texture).stem().string() + ".png";
                    const ImageRgba decoded = decode_dds(library.read(texture));
                    write_png(texture_dir / png, decoded);
                    if (!look.tints.contains(family.id)) {
                        look.tints[family.id] = average_color(decoded);
                    }
                }
            } catch (const std::exception& e) {
                std::cerr << "  warning: shader " << child.shader << ": " << e.what() << "\n";
            }
            children_json += std::format("{}{{\"shader\": \"{}\", \"texture\": \"{}\", \"weight\": {}}}",
                                         children_json.empty() ? "" : ", ", child.shader, png, child.weight);
        }
        families_json += std::format(
            "{}\n    {{\"id\": {}, \"name\": \"{}\", \"color\": [{}, {}, {}], \"size\": {}, \"feather_clamp\": {}, "
            "\"samples\": {}, \"children\": [{}]}}",
            f ? "," : "", family.id, family.name, family.color[0], family.color[1], family.color[2],
            family.shader_size, family.feather_clamp, family_samples[f], children_json);
    }

    std::ofstream meta(prefix.string() + ".json", std::ios::binary);
    meta << std::format(
        "{{\n  \"source\": \"{}\",\n  \"samples\": {},\n  \"spacing\": {},\n  \"origin_x\": {},\n  \"origin_z\": {},\n"
        "  \"min_height\": {},\n  \"max_height\": {},\n  \"format\": \"float32 little-endian, row-major, rows along +Z\",\n"
        "  \"shader_format\": \"uint8 index into shader_families (255: none), row-major, rows along +Z\",\n"
        "  \"texture_dir\": \"{}\",{}\n  \"shader_families\": [{}\n  ]\n}}\n",
        trn, grid.samples, grid.spacing, grid.origin_x, grid.origin_z, *lo, *hi, texture_dir.filename().string(),
        void_height.empty() ? "" : "\n  \"void\": true,", families_json);
    if (const size_t tables = write_water(library, terrain, trn, prefix)) {
        std::cerr << std::format("{} water table(s) -> {}.water\n", tables, prefix.string());
    }
    write_png(prefix.string() + "_preview.png", hillshade(grid));
    write_png(prefix.string() + "_ground_preview.png", hillshade(grid, &terrain, &look));
    std::cerr << std::format("heights {:.1f} .. {:.1f} m; wrote {}.r32/.shaders/.json, previews, and textures\n", *lo,
                             *hi, prefix.string());
    for (size_t f = 0; f < terrain.shader_families.size(); ++f) {
        if (family_samples[f] > 0) {
            std::cerr << std::format("  {:>5.1f}%  {}\n", 100.0 * double(family_samples[f]) / double(grid.shaders.size()),
                                     terrain.shader_families[f].name);
        }
    }

    const std::string snapshot_path = option(args, "--snapshot");
    if (!snapshot_path.empty()) {
        const double far_x = grid.origin_x + grid.spacing * (grid.samples - 1);
        const double far_z = grid.origin_z + grid.spacing * (grid.samples - 1);
        std::vector<double> errors;
        for (const SnapshotNode& node : parse_world_snapshot(library.read(snapshot_path))) {
            if (node.parent_id != 0 || node.position.x < grid.origin_x || node.position.x > far_x ||
                node.position.z < grid.origin_z || node.position.z > far_z) {
                continue;
            }
            errors.push_back(node.position.y - grid.sample_world(node.position.x, node.position.z));
        }
        if (errors.empty()) {
            std::cerr << "no snapshot objects in the region\n";
        } else {
            std::vector<double> magnitudes;
            for (const double e : errors) {
                magnitudes.push_back(std::abs(e));
            }
            std::sort(magnitudes.begin(), magnitudes.end());
            const auto within = [&](double limit) {
                return 100.0 * double(std::upper_bound(magnitudes.begin(), magnitudes.end(), limit) - magnitudes.begin()) /
                       double(magnitudes.size());
            };
            std::cerr << std::format(
                "snapshot check: {} world objects; |object y - terrain| median {:.2f} m, 90th pct {:.2f} m; "
                "within 1 m {:.0f}%, within 3 m {:.0f}%\n",
                magnitudes.size(), magnitudes[magnitudes.size() / 2], magnitudes[magnitudes.size() * 9 / 10], within(1.0),
                within(3.0));
        }
    }
    return 0;
}

// pad-check: whether the ground under every placed object Galaxies levelled
// ground for (GroundPad: its template's terrain layer) is level with it in a
// bake: the snapshot's objects in the world, at their own heights, and the
// hub files' [place]s, at their Height or the ground at their Position. One
// whose fully levelled ground rises more than --rise m (default 0.5) over it,
// a building sunk in the ground, or falls more than --drop m (default 1)
// under it, a building in the air, is listed; exits 1 if any is.
int cmd_pad_check(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    const std::string rise_text = option(args, "--rise"), drop_text = option(args, "--drop");
    const double rise = rise_text.empty() ? 0.5 : std::stod(rise_text);
    const double drop = drop_text.empty() ? 1.0 : std::stod(drop_text);
    TreLibrary library(args[0]);
    const core::Heightfield field = core::load_bake(args[1]);
    const auto ground = [&](double x, double z) { return field.height_at(-x, z); };
    std::vector<GroundPad> pads;
    if (const std::string snapshot = option(args, "--snapshot"); !snapshot.empty()) {
        ObjectTemplates templates(library);
        std::map<std::string, std::vector<GroundPad::Area>> layers;
        for (const SnapshotNode& node : parse_world_snapshot(library.read(snapshot))) {
            if (node.parent_id != 0 || off_world(node.position)) continue;
            GroundPad pad = ground_pad(library, templates, layers, node.template_name, node.position.x,
                                       node.position.z, node.position.y, node.rotation);
            if (pad.areas.empty()) continue;
            pad.name = std::format("{} at {:.0f} {:.0f} (snapshot {})", node.template_name, node.position.x,
                                   node.position.z, node.id);
            pads.push_back(std::move(pad));
        }
    }
    for (GroundPad& pad : place_pads(library, options(args, "--hub"), ground)) pads.push_back(std::move(pad));
    size_t bad = 0;
    for (const GroundPad& pad : pads) {
        const PadMisfit m = pad_misfit(pad, ground);
        if (m.rise <= rise && m.drop <= drop) continue;
        ++bad;
        std::cout << std::format("{}: height {:.2f}; the ground rises {:.1f} m over it (at {:.0f} {:.0f}), falls {:.1f} "
                                 "m under it (at {:.0f} {:.0f})\n",
                                 pad.name, pad.height, m.rise, m.rise_at[0], m.rise_at[1], m.drop, m.drop_at[0],
                                 m.drop_at[1]);
    }
    std::cout << std::format("{} levelled objects, {} not level with their ground (over {} m rise, {} m drop)\n",
                             pads.size(), bad, rise, drop);
    return bad ? 1 : 0;
}

int cmd_terrain_trace(const std::vector<std::string>& args) {
    const std::string trn = option(args, "--trn");
    const auto at = std::find(args.begin(), args.end(), "--at");
    if (args.empty() || trn.empty() || at == args.end() || at + 2 >= args.end()) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    const ProceduralTerrain terrain = parse_procedural_terrain(library.read(trn));
    for (const std::string& line : trace_terrain(terrain, std::stod(*(at + 1)), std::stod(*(at + 2)))) {
        std::cout << line << "\n";
    }
    return 0;
}

// Every player structure a structures file lists (docs/HOUSING.md).
int cmd_export_structures(const std::vector<std::string>& args) {
    if (args.size() < 3) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    return export_structures(library, args[1], args[2], std::cerr) > 0 ? 0 : 1;
}

// Decor (docs/HOUSING.md, Part 2): the furniture as items, and their models.
int cmd_decor_catalog(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    return write_decor_catalog(library, args[1], std::cerr) > 0 ? 0 : 1;
}

int cmd_export_decor(const std::vector<std::string>& args) {
    if (args.size() < 3) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    return export_decor(library, args[1], args[2], std::cerr) > 0 ? 0 : 1;
}

// The Galaxies UI skin (docs/GALAXIES_UI_SKIN.md): skin.json and its textures.
int cmd_export_ui_skin(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    return export_ui_skin(library, args[1], std::cerr) > 0 ? 0 : 1;
}

int cmd_export_building(const std::vector<std::string>& args) {
    const std::string pob = option(args, "--pob"), name = option(args, "--name");
    if (args.size() < 2 || pob.empty() || name.empty()) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    // (Files a later patch deleted by emptying them, from the patch before:
    // the Star Destroyer interior, docs/DUNGEONS.md, H5.)
    library.restore_deleted(std::find(args.begin(), args.end(), "--restore-deleted") != args.end());
    export_building(library, pob, name, args[1], std::cerr);
    std::cerr << "wrote " << (std::filesystem::path(args[1]) / (name + ".gltf")).string() << " and .json\n";
    return 0;
}

// Parses every building (.pob) and floor (.flr), and loads every cell mesh.
int cmd_pob_check(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    size_t buildings = 0, cells = 0, floors = 0, lights = 0, failed = 0;
    std::map<std::string, std::pair<size_t, std::string>> failures;  // reason -> (count, first path)
    size_t deleted = 0;
    for (const std::string& path : library.paths()) {
        if (!path.ends_with(".flr") && !path.ends_with(".pob")) {
            continue;
        }
        try {
            const std::vector<uint8_t> bytes = library.read(path);
            if (bytes.empty()) {
                ++deleted;  // a later patch replaced the file with an empty one
            } else if (path.ends_with(".flr")) {
                parse_floor(bytes);
                ++floors;
            } else {
                const PortalLayout layout = parse_portal_layout(bytes);
                for (const PortalLayout::Cell& cell : layout.cells) {
                    load_static_appearance(library, cell.appearance);
                    lights += cell.lights.size();
                }
                ++buildings;
                cells += layout.cells.size();
            }
        } catch (const std::exception& e) {
            auto& [count, first] = failures[extension_of(path) + ": " + e.what()];
            if (count++ == 0) {
                first = path;
            }
            ++failed;
        }
    }
    std::cout << std::format("{} buildings ({} cells, {} lights), {} floors parsed; {} deleted by patches; {} failed\n",
                             buildings, cells, lights, floors, deleted, failed);
    for (const auto& [reason, entry] : failures) {
        std::cout << std::format("  {:>5}  {}  (e.g. {})\n", entry.first, reason, entry.second);
    }
    return failed == 0 ? 0 : 1;
}

// One file out of the archives, as stored (decompressed). Write it only to
// gitignored places (game/imported_assets/, a scratch directory).
int cmd_extract(const std::vector<std::string>& args) {
    if (args.size() < 3) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    const std::vector<uint8_t> data = library.read(normalize_path(args[1]));
    std::ofstream out(args[2], std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    return out ? 0 : 1;
}

// Every path listed in a text file (one per line, '#' comments) to out_dir,
// under its file name. Lists the ones that failed; exit code 1 if any did.
int cmd_extract_list(const std::vector<std::string>& args) {
    if (args.size() < 3) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    std::ifstream list(args[1], std::ios::binary);
    if (!list) {
        std::cerr << "cannot open " << args[1] << "\n";
        return 1;
    }
    const std::filesystem::path out_dir(args[2]);
    std::filesystem::create_directories(out_dir);
    size_t done = 0;
    std::vector<std::string> failed;
    std::string line;
    while (std::getline(list, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        const size_t start = line.find_first_not_of(" \t");
        if (start == std::string::npos || line[start] == '#') {
            continue;
        }
        const std::string path = normalize_path(line.substr(start));
        try {
            const std::vector<uint8_t> data = library.read(path);
            std::ofstream out(out_dir / path.substr(path.find_last_of('/') + 1), std::ios::binary);
            out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
            if (!out) {
                throw std::runtime_error("cannot write");
            }
            ++done;
        } catch (const std::exception& e) {
            failed.push_back(path + ": " + e.what());
        }
    }
    std::cout << std::format("extracted {} file(s) to {}\n", done, out_dir.string());
    for (const std::string& f : failed) {
        std::cerr << "failed " << f << "\n";
    }
    return failed.empty() ? 0 : 1;
}

int cmd_datatable(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    const DataTable table = parse_datatable(library.read(normalize_path(args[1])));
    const std::string match = option(args, "--match");
    for (size_t c = 0; c < table.columns.size(); ++c) {
        std::cout << (c ? "\t" : "") << table.columns[c] << " (" << table.types[c] << ")";
    }
    std::cout << "\n";
    for (size_t row = 0; row < table.rows.size(); ++row) {
        std::string line;
        for (size_t c = 0; c < table.columns.size(); ++c) {
            line += (c ? "\t" : "") + table.text(row, int(c));
        }
        if (match.empty() || line.find(match) != std::string::npos) {
            std::cout << line << "\n";
        }
    }
    return 0;
}

// Galaxies' socials (its emotes: string/en/socials.stf) as the game reads
// them (core/socials.h): a line each, tab-separated: the name, its three
// animations (alone, to oneself, to someone), then its lines: alone (you,
// others), to oneself (you, others), to someone (you, others, them). In
// each social's string, lines 1-3 are the animations and 5, 8, 11, 14, 17,
// 26, 35 those lines ("~": none); the rest are left empty in every one.
int cmd_export_socials(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    const StringTable table = parse_string_table(library.read("string/en/socials.stf"));
    const std::filesystem::path out_path = args[1];
    if (out_path.has_parent_path()) std::filesystem::create_directories(out_path.parent_path());
    std::ofstream out(out_path, std::ios::binary);
    if (!out) {
        std::cerr << "cannot write " << out_path.string() << "\n";
        return 1;
    }
    out << "# Galaxies' socials (swgtool export-socials, string/en/socials.stf): name, animations "
           "(alone, self, target), alone (you, others), self (you, others), target (you, others, them)\n";
    constexpr size_t columns[] = {1, 2, 3, 5, 8, 11, 14, 17, 26, 35};
    size_t written = 0;
    for (const auto& [name, text] : table) {
        std::vector<std::string> lines;
        size_t start = 0;
        while (start <= text.size()) {
            const size_t nl = text.find('\n', start);
            lines.push_back(text.substr(start, nl == std::string::npos ? std::string::npos : nl - start));
            if (nl == std::string::npos) break;
            start = nl + 1;
        }
        if (lines.size() < 36 || name.empty() || name.find_first_of(" \t") != std::string::npos) continue;
        std::string row = name;
        for (const size_t c : columns) {
            std::string cell = lines[c];
            for (char& ch : cell) {
                if (ch == '\t' || ch == '\r') ch = ' ';
            }
            const size_t first = cell.find_first_not_of(' ');
            const size_t last = cell.find_last_not_of(' ');
            cell = first == std::string::npos ? std::string() : cell.substr(first, last - first + 1);
            if (cell == "~") cell.clear();
            row += "\t" + cell;
        }
        out << row << "\n";
        ++written;
    }
    std::cerr << std::format("{} socials -> {}\n", written, out_path.string());
    return written > 0 ? 0 : 1;
}

int cmd_export_city(const std::vector<std::string>& args) {
    const auto center = std::find(args.begin(), args.end(), "--center");
    CityExport city;
    // --area <name> <x> <z> <radius>, repeated: several towns on one bake;
    // --site, likewise: a site out in the country (CityArea::site);
    // --open-site, a site whose outside floors the terrain is taken away over
    // however deep (CityArea::open_outside).
    for (size_t i = 0; i + 4 < args.size(); ++i) {
        if (args[i] == "--area" || args[i] == "--site" || args[i] == "--open-site") {
            city.areas.push_back({args[i + 1], std::stod(args[i + 2]), std::stod(args[i + 3]), std::stod(args[i + 4]),
                                  args[i] != "--area", args[i] == "--open-site"});
        }
    }
    const bool one_center = center != args.end() && center + 2 < args.end() && !option(args, "--radius").empty();
    if (args.size() < 2 || option(args, "--snapshot").empty() || (!one_center && city.areas.empty())) {
        std::cerr << usage;
        return 2;
    }
    TreLibrary library(args[0]);
    // (A site's building a later patch deleted: the Star Destroyer's
    // interior on dungeon1, docs/DUNGEONS.md, H5.)
    library.restore_deleted(std::find(args.begin(), args.end(), "--restore-deleted") != args.end());
    city.bake = args[1];
    city.snapshot = option(args, "--snapshot");
    if (one_center) {
        city.center_x = std::stod(*(center + 1));
        city.center_z = std::stod(*(center + 2));
        city.radius = std::stod(option(args, "--radius"));
    }
    const std::vector<std::string> hubs = options(args, "--hub");
    for (size_t i = 0; i < hubs.size(); ++i) {
        if (i == 0) {
            city.hub = hubs[i];
        } else {
            city.more_hubs.push_back(hubs[i]);
        }
    }
    export_city(library, city, std::cout);
    return 0;
}

int cmd_export_people(const std::vector<std::string>& args) {
    const std::string hub = option(args, "--hub");
    if (args.size() < 2 || hub.empty()) {
        std::cerr << usage;
        return 2;
    }
    const std::string bf2_lvl = option(args, "--bf2-lvl");
    std::optional<bf2::AnimationSkeleton> bf2_skeleton;
    std::vector<bf2::Animation> bf2_anims;
    const std::vector<std::string> soldier_clips = {
        "human_rifle_stand_idle_emote_full",
        "human_rifle_stand_runforward",
        "human_rifle_stand_runbackward",
        "human_rifle_stand_shoot_full",
        "human_rifle_stand_reload_full",
        "human_rifle_stand_shoot_secondary_full",
        "human_rifle_stand_hitfront",
        "human_rifle_stand_death_forward",
        "human_rifle_stand_death_backward",
        "human_rifle_crouch_idle_emote_full",
        "human_rifle_crouch_walkforward",
        "human_rifle_crouch_walkbackward",
        "human_rifle_crouch_shoot_full",
        "human_rifle_crouch_reload_full",
        "human_rifle_crouch_hitfront",
        "human_rifle_diveforward",
        "human_rifle_jump",
        "human_rifle_fall",
        "human_rifle_landsoft",
        "human_pistol_stand_runforward",
        "human_pistol_stand_shoot",
        "human_pistol_stand_reload",
        "human_pistol_crouch_walkforward",
        "human_pistol_crouch_shoot",
        "human_pistol_crouch_reload",
    };
    if (!bf2_lvl.empty()) {
        std::ifstream lvl_file(bf2_lvl, std::ios::binary);
        if (!lvl_file) {
            throw std::runtime_error("cannot open " + bf2_lvl);
        }
        const std::vector<uint8_t> lvl(std::istreambuf_iterator<char>(lvl_file), {});
        const bf2::UcfbNode root = bf2::parse_ucfb(lvl);
        for (const char* bank : {"human_0", "human_1", "human_3"}) {
            const bf2::UcfbNode* zaf = bf2::find_named_chunk(root, "zaf_", bank);
            const bf2::UcfbNode* zaa = bf2::find_named_chunk(root, "zaa_", bank);
            if (!bf2_skeleton && zaf && zaf->child("BIN_")) {
                bf2_skeleton = bf2::parse_animation_skeleton(zaf->child("BIN_")->data);
            }
            if (zaa && zaa->child("BIN_")) {
                auto bank_anims = bf2::parse_animation_bank(zaa->child("BIN_")->data);
                bf2_anims.insert(bf2_anims.end(), std::make_move_iterator(bank_anims.begin()),
                                 std::make_move_iterator(bank_anims.end()));
            }
        }
    }
    HubClipProvider bandit_clips;
    if (bf2_skeleton) {
        const auto mapping = retarget::humanoid_mapping();
        bandit_clips = [mapping, &bf2_skeleton, &bf2_anims, &soldier_clips](const Skeleton& skel) {
            std::vector<AnimationClip> out;
            for (const std::string& clip_name : soldier_clips) {
                const uint32_t h = bf2::name_hash(clip_name);
                for (const bf2::Animation& a : bf2_anims) {
                    if (a.name_hash == h) {
                        out.push_back(retarget::retarget_animation(skel, *bf2_skeleton, a, mapping, clip_name));
                        break;
                    }
                }
            }
            return out;
        };
    }
    TreLibrary library(args[0]);
    CityExport city;
    city.bake = args[1];
    city.hub = hub;
    export_hub_people(library, city, std::cout, bandit_clips);
    return 0;
}

int cmd_snapshot(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    const std::string match = option(args, "--match");
    const auto near = std::find(args.begin(), args.end(), "--near");
    const bool use_near = near != args.end() && near + 3 < args.end();
    const double nx = use_near ? std::stod(*(near + 1)) : 0, nz = use_near ? std::stod(*(near + 2)) : 0;
    const double radius = use_near ? std::stod(*(near + 3)) : 0;
    // --inside <id>: the objects inside that building instead, with their cell.
    const std::string inside_text = option(args, "--inside");
    const int32_t inside = inside_text.empty() ? 0 : int32_t(std::stol(inside_text));

    TreLibrary library(args[0]);
    const std::vector<SnapshotNode> nodes = parse_world_snapshot(library.read(args[1]));
    std::unordered_map<int32_t, size_t> children;
    for (const SnapshotNode& node : nodes) {
        ++children[node.parent_id];
    }
    size_t shown = 0;
    for (const SnapshotNode& node : nodes) {
        if (node.parent_id != inside || (!match.empty() && node.template_name.find(match) == std::string::npos) ||
            (use_near && std::hypot(node.position.x - nx, node.position.z - nz) > radius)) {
            continue;
        }
        // Yaw about +Y, in degrees, from the (w, x, y, z) rotation.
        const Quat& q = node.rotation;
        const double yaw = std::atan2(2.0 * (q.w * q.y + q.x * q.z), 1.0 - 2.0 * (q.y * q.y + q.x * q.x)) * 180.0 / 3.14159265358979;
        std::cout << std::format("{:>10}  ({:9.2f}, {:7.2f}, {:9.2f})  yaw {:7.2f}  {:>3} {}  {}\n", node.id,
                                 node.position.x, node.position.y, node.position.z, yaw,
                                 inside != 0 ? node.cell_index : int32_t(children[node.id]),
                                 inside != 0 ? "cell    " : "contents", node.template_name);
        ++shown;
    }
    std::cerr << std::format("{} of {} objects\n", shown, nodes.size());
    return 0;
}

std::string json_escape(std::string_view s) {
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}

int cmd_export_species(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path out_root = args[1];
    const std::string bf2_lvl = option(args, "--bf2-lvl");
    const std::string only_species = option(args, "--species");
    const std::string max_hairs_opt = option(args, "--max-hairs");
    const size_t max_hairs = max_hairs_opt.empty() ? 12 : size_t(std::max(0, std::stoi(max_hairs_opt)));
    // More of Galaxies' clips: the `Animation = ` lines of an ini (what
    // actions play: game/professions/action_looks.ini).
    std::vector<std::string> body_clips = galaxies_body_clips();
    if (const std::string clips_from = option(args, "--clips-from"); !clips_from.empty()) {
        add_clips_from_ini(body_clips, clips_from);
    }

    TreLibrary library(args[0]);
    ObjectTemplates templates(library);

    // --emotes: the clips Galaxies' socials play (string/en/socials.stf: each
    // social's lines 1-3 name its animations), all_b_emt_<animation>, those
    // it has (its facial ones, face_*, aren't body clips). In a file of their
    // own beside each species' (<species>_emotes.gltf: its skeleton's joints
    // and the clips, no meshes), which the game loads the first time someone
    // of that species emotes: the species' own file, loaded for every
    // character, stays as quick to load.
    std::vector<std::string> emote_clips;
    if (std::find(args.begin(), args.end(), "--emotes") != args.end()) {
        const StringTable socials = parse_string_table(library.read("string/en/socials.stf"));
        size_t added = 0;
        for (const auto& [name, text] : socials) {
            size_t start = 0;
            for (int line = 0; line <= 3 && start <= text.size(); ++line) {
                const size_t nl = text.find('\n', start);
                std::string anim = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
                start = nl == std::string::npos ? text.size() + 1 : nl + 1;
                while (!anim.empty() && (anim.back() == ' ' || anim.back() == '\r')) anim.pop_back();
                if (line == 0 || anim.empty() || anim == "~") continue;
                const std::string clip = "all_b_emt_" + anim;
                if (library.contains("appearance/animation/" + clip + ".ans") &&
                    std::find(body_clips.begin(), body_clips.end(), clip) == body_clips.end() &&
                    std::find(emote_clips.begin(), emote_clips.end(), clip) == emote_clips.end()) {
                    emote_clips.push_back(clip);
                    ++added;
                }
            }
        }
        std::cerr << std::format("emotes: {} clips\n", added);
    }

    // --social: drinking, held and a sip (the cantinas'
    // patrons: game/rendering/cantina_life.gd), in a file of their own beside
    // each species' (<species>_social.gltf), as the emotes are.
    std::vector<std::string> social_clips;
    if (std::find(args.begin(), args.end(), "--social") != args.end()) {
        // (Not drink_ambient_03 or int_drink: they hold an arm up high.)
        for (const char* clip : {"all_b_idl_drink", "all_b_idl_drink_ambient_01"}) {
            if (library.contains(std::string("appearance/animation/") + clip + ".ans")) {
                social_clips.push_back(clip);
            }
        }
        std::cerr << std::format("social: {} clips\n", social_clips.size());
    }

    // Customization metadata & bald rules.
    DataTable cust_table;
    if (library.contains("datatables/customization/customization_data.iff")) {
        cust_table = parse_datatable(library.read("datatables/customization/customization_data.iff"));
    }
    std::map<std::string, bool> allow_bald_map;
    if (library.contains("datatables/customization/allow_bald.iff")) {
        const DataTable bald_table = parse_datatable(library.read("datatables/customization/allow_bald.iff"));
        for (size_t r = 0; r < bald_table.rows.size(); ++r) {
            if (bald_table.rows[r].size() >= 2) {
                allow_bald_map[bald_table.text(r, 0)] = (bald_table.number(r, 1) != 0.0f);
            }
        }
    }

    // Load Battlefront II soldier animations once if requested.
    std::optional<bf2::AnimationSkeleton> bf2_skeleton;
    std::vector<bf2::Animation> bf2_anims;
    const std::vector<std::string> soldier_clips = {
        "human_rifle_stand_idle_emote_full",
        "human_rifle_stand_runforward",
        "human_rifle_stand_runbackward",
        "human_rifle_stand_shoot_full",
        "human_rifle_stand_reload_full",
        "human_rifle_stand_shoot_secondary_full",
        "human_rifle_stand_hitfront",
        "human_rifle_stand_death_forward",
        "human_rifle_stand_death_backward",
        "human_rifle_crouch_idle_emote_full",
        "human_rifle_crouch_walkforward",
        "human_rifle_crouch_walkbackward",
        "human_rifle_crouch_shoot_full",
        "human_rifle_crouch_reload_full",
        "human_rifle_crouch_hitfront",
        "human_rifle_diveforward",
        "human_rifle_jump",
        "human_rifle_fall",
        "human_rifle_landsoft",
        // human_3: the pistol's (Battlefront has no idle or run backward for it).
        "human_pistol_stand_runforward",
        "human_pistol_stand_shoot",
        "human_pistol_stand_reload",
        "human_pistol_crouch_walkforward",
        "human_pistol_crouch_shoot",
        "human_pistol_crouch_reload",
        // human_2: the bazooka's.
        "human_bazooka_stand_idle_emote",
        "human_bazooka_stand_runforward",
        "human_bazooka_stand_runbackward",
        "human_bazooka_stand_shoot_full",
        "human_bazooka_stand_reload_full",
        "human_bazooka_crouch_idle_emote",
        "human_bazooka_crouch_walkforward",
        "human_bazooka_crouch_walkbackward",
        "human_bazooka_crouch_shoot",
        "human_bazooka_crouch_reload",
        // human_4: riders' (a vehicle's Pilot9Pose, nine still poses, or its
        // PilotAnimation): on speeder bikes, BARC speeders and STAPs, and
        // seated; and turret gunners' (the minigun, dish cannon and
        // recoilless turrets) and drivers'.
        "human_speederbike_9pose",
        "human_barc_9pose",
        "human_stap_ride",
        "human_speederbike_sit",
        "human_minigun_9pose",
        "human_dishcannon_9pose",
        "human_drive",
        "human_drivesnowspeeder",
        "human_ride",
        // human_sabre (a side's lvl: --bf2-melee): Battlefront's melee
        // heroes' stance, swings with their recoveries, guard and dash, for
        // Galaxies' melee weapons (game/rendering/soldier.gd MELEE_KINDS).
        "human_sabre_stand_idle_emote_full",
        "human_sabre_stand_attack1a_full",
        "human_sabre_stand_attack1a_end_full",
        "human_sabre_stand_attack1b_full",
        "human_sabre_stand_attack1b_end_full",
        "human_sabre_stand_attack1c_full",
        "human_sabre_stand_block_idle_full",
        "human_sabre_stand_block_front1_full",
        "human_sabre_stand_dashattack_full",
    };
    if (!bf2_lvl.empty()) {
        // Its banks: ingame.lvl's soldiers', and the melee heroes' from a
        // side's lvl (all.lvl has human_sabre).
        std::vector<std::pair<std::string, std::vector<std::string>>> sources = {
            {bf2_lvl, {"human_0", "human_1", "human_2", "human_3", "human_4"}}};
        if (const std::string melee = option(args, "--bf2-melee"); !melee.empty()) {
            sources.push_back({melee, {"human_sabre"}});
        }
        for (const auto& [path, banks] : sources) {
            std::ifstream lvl_file(path, std::ios::binary);
            if (!lvl_file) {
                throw std::runtime_error("cannot open " + path);
            }
            const std::vector<uint8_t> lvl(std::istreambuf_iterator<char>(lvl_file), {});
            const bf2::UcfbNode root = bf2::parse_ucfb(lvl);
            for (const std::string& bank : banks) {
                const bf2::UcfbNode* zaf = bf2::find_named_chunk(root, "zaf_", bank);
                const bf2::UcfbNode* zaa = bf2::find_named_chunk(root, "zaa_", bank);
                if (!bf2_skeleton && zaf && zaf->child("BIN_")) {
                    bf2_skeleton = bf2::parse_animation_skeleton(zaf->child("BIN_")->data);
                }
                if (zaa && zaa->child("BIN_")) {
                    auto bank_anims = bf2::parse_animation_bank(zaa->child("BIN_")->data);
                    bf2_anims.insert(bf2_anims.end(), std::make_move_iterator(bank_anims.begin()),
                                     std::make_move_iterator(bank_anims.end()));
                } else if (bank == "human_sabre") {
                    std::cerr << "no animation bank '" << bank << "' in " << path << "\n";
                }
            }
        }
    }

    // --bf2-sabre: Battlefront II's saber banks whole, for melee and
    // lightsabers (docs/JEDI.md): human_sabre (all.lvl), human_doublesabre
    // (jed.lvl) and Vader's (imp.lvl: two-handed weapons' heavier swings),
    // each clip named by hashing what the side files' combos play
    // (bf2::saber_clip_candidates), retargeted from its bank's own skeleton
    // (Vader's is taller). In a file of their own beside each species'
    // (<species>_melee.gltf), loaded the first time someone holds a melee
    // weapon, as the emotes are.
    std::vector<SaberBank> saber_banks;
    if (const std::string lvl_pc = option(args, "--bf2-sabre"); !lvl_pc.empty()) {
        saber_banks = load_saber_banks(lvl_pc);
    }

    const int c_sp = cust_table.column("SPECIES_GENDER");
    const int c_grp = cust_table.column("CUSTOMIZATION_GROUP");
    const int c_type = cust_table.column("TYPE");
    const int c_name = cust_table.column("CUSTOMIZATION_NAME");
    const int c_vars = cust_table.column("VARIABLES");
    const int c_scale = cust_table.column("IS_SCALE");
    const int c_rev = cust_table.column("REVERSE");
    const int c_disc = cust_table.column("DISCRETE");

    const std::string weapon_lod = library.contains("appearance/lod/wp_carbine_e11.lod")
                                       ? "appearance/lod/wp_carbine_e11.lod"
                                       : std::string();
    const std::vector<retarget::BoneMapping> mapping = retarget::humanoid_mapping();
    size_t exported_count = 0;

    for (const core::SpeciesDef& sp : core::all_species()) {
        if (!only_species.empty() && sp.id != only_species && sp.code != only_species) {
            continue;
        }
        for (const char* gender : {"male", "female"}) {
            const std::string sg = sp.id + "_" + gender;
            const std::string tpl_path = "object/creature/player/shared_" + sg + ".iff";
            if (!library.contains(tpl_path)) {
                std::cerr << "skipping missing template " << tpl_path << "\n";
                continue;
            }
            const SharedObjectTemplate& tpl = templates.shared(tpl_path);
            const std::filesystem::path sp_dir = out_root / sg;

            CharacterExport req;
            req.name = sg;
            req.appearances = {tpl.appearance};
            req.weapon_lod = weapon_lod;

            const Skeleton skel = load_appearance_skeleton(library, tpl.appearance);
            if (bf2_skeleton) {
                for (const std::string& clip_name : soldier_clips) {
                    const uint32_t h = bf2::name_hash(clip_name);
                    for (const bf2::Animation& a : bf2_anims) {
                        if (a.name_hash == h) {
                            req.clips.push_back(retarget::retarget_animation(skel, *bf2_skeleton, a, mapping, clip_name));
                            break;
                        }
                    }
                }
            }
            // Galaxies' own clips, on the species' skeleton
            // (game/rendering/soldier.gd plays them).
            for (const std::string& stem : body_clips) {
                const std::string ans = "appearance/animation/" + stem + ".ans";
                if (library.contains(ans)) {
                    req.clips.push_back(sample_animation(parse_keyframe_animation(library.read(ans)), skel, stem));
                }
            }

            std::ostringstream dummy_log;
            const CharacterBounds bounds = export_character(library, req, sp_dir, dummy_log);
            if (!emote_clips.empty()) {
                CharacterExport emotes;
                emotes.name = sg + "_emotes";
                emotes.appearances = {tpl.appearance};
                emotes.export_appearance_meshes = false;
                for (const std::string& stem : emote_clips) {
                    const std::string ans = "appearance/animation/" + stem + ".ans";
                    emotes.clips.push_back(sample_animation(parse_keyframe_animation(library.read(ans)), skel, stem));
                }
                std::ostringstream emotes_log;
                export_character(library, emotes, sp_dir, emotes_log);
            }
            if (!social_clips.empty()) {
                CharacterExport social;
                social.name = sg + "_social";
                social.appearances = {tpl.appearance};
                social.export_appearance_meshes = false;
                for (const std::string& stem : social_clips) {
                    const std::string ans = "appearance/animation/" + stem + ".ans";
                    social.clips.push_back(sample_animation(parse_keyframe_animation(library.read(ans)), skel, stem));
                }
                std::ostringstream social_log;
                export_character(library, social, sp_dir, social_log);
            }
            if (!saber_banks.empty()) {
                CharacterExport melee;
                melee.name = sg + "_melee";
                melee.appearances = {tpl.appearance};
                melee.export_appearance_meshes = false;
                for (const SaberBank& sb : saber_banks) {
                    for (const auto& [clip_name, a] : sb.clips) {
                        melee.clips.push_back(retarget::retarget_animation(skel, sb.skeleton, a, mapping, clip_name));
                    }
                }
                std::ostringstream melee_log;
                export_character(library, melee, sp_dir, melee_log);
            }

            // Collect blend shape names from the species' body/head meshes.
            std::set<std::string> blend_names;
            const SkeletalAppearance app = parse_skeletal_appearance(library.read(tpl.appearance));
            for (const std::string& gen : app.mesh_generators) {
                const std::string mgn = gen.ends_with(".lmg") ? parse_mesh_lod_list(library.read(gen)).at(0) : gen;
                const SkinnedMesh sm = parse_skinned_mesh(library.read(mgn));
                for (const auto& bt : sm.blend_targets) {
                    blend_names.insert(bt.name);
                }
            }

            // Find & export hair SATs for this species/gender.
            const char g_char = gender[0];
            std::vector<std::string> hair_sats;
            for (int i = 1; i <= 50; ++i) {
                const std::string p1 = std::format("appearance/{}_{}_hair_s{:02d}.sat", sp.code, g_char, i);
                const std::string p2 = std::format("appearance/{}_hair_s{:02d}_{}.sat", sp.code, i, g_char);
                if (library.contains(p1)) hair_sats.push_back(p1);
                else if (library.contains(p2)) hair_sats.push_back(p2);
            }
            if (hair_sats.size() > max_hairs && max_hairs > 0) {
                std::vector<std::string> sampled;
                for (size_t i = 0; i < max_hairs; ++i) {
                    sampled.push_back(hair_sats[(i * hair_sats.size()) / max_hairs]);
                }
                hair_sats = std::move(sampled);
            }

            struct HairInfo {
                std::string id;
                std::string name;
                std::string gltf;
            };
            std::vector<HairInfo> hairs;
            const std::filesystem::path hair_dir = sp_dir / "hairs";
            for (size_t hi = 0; hi < hair_sats.size(); ++hi) {
                const SkeletalAppearance hair_app = parse_skeletal_appearance(library.read(hair_sats[hi]));
                if (hair_app.mesh_generators.empty()) continue;
                const std::string stem = std::filesystem::path(hair_sats[hi]).stem().string();
                CharacterExport hreq;
                hreq.name = stem;
                hreq.appearances = {tpl.appearance};
                hreq.meshes = hair_app.mesh_generators;
                hreq.export_appearance_meshes = false;
                export_character(library, hreq, hair_dir, dummy_log);
                hairs.push_back({stem, std::format("Style {}", hi + 1), "hairs/" + stem + ".gltf"});
            }

            // Compute eye height from Head joint global Y if present.
            double eye_y = bounds.max.y * 0.90;
            const int head_idx = skel.find("Head");
            if (head_idx >= 0) {
                const auto globals = skel.global_transforms();
                eye_y = double(to_gltf(globals[size_t(head_idx)]).at(1, 3)) + 0.08;
            }
            const bool allow_bald = allow_bald_map.contains(sg) ? allow_bald_map[sg] : hairs.empty();

            std::ofstream meta(sp_dir / (sg + ".species.json"), std::ios::binary);
            meta << "{\n";
            meta << "  \"species\": " << json_escape(sp.id) << ",\n";
            meta << "  \"gender\": " << json_escape(gender) << ",\n";
            meta << "  \"code\": " << json_escape(sp.code) << ",\n";
            meta << "  \"allow_bald\": " << (allow_bald ? "true" : "false") << ",\n";
            meta << std::format("  \"collision_radius\": {:g}, \"collision_height\": {:g}, \"eye_height\": {:.3f},\n",
                                tpl.collision_radius, tpl.collision_height, eye_y);
            meta << std::format("  \"bounds\": {{\"min\": [{:.3f}, {:.3f}, {:.3f}], \"max\": [{:.3f}, {:.3f}, {:.3f}]}},\n",
                                bounds.min.x, bounds.min.y, bounds.min.z, bounds.max.x, bounds.max.y, bounds.max.z);
            meta << "  \"blend_shapes\": [";
            size_t bi = 0;
            for (const std::string& b : blend_names) {
                meta << (bi++ ? ", " : "") << json_escape(b);
            }
            meta << "],\n  \"hairs\": [";
            for (size_t hi = 0; hi < hairs.size(); ++hi) {
                meta << (hi ? ", " : "")
                     << std::format("{{\"id\": {}, \"name\": {}, \"gltf\": {}}}", json_escape(hairs[hi].id),
                                    json_escape(hairs[hi].name), json_escape(hairs[hi].gltf));
            }
            meta << "],\n  \"customizations\": [\n";
            size_t ci = 0;
            if (c_sp >= 0 && c_grp >= 0 && c_type >= 0 && c_name >= 0 && c_vars >= 0) {
                for (size_t r = 0; r < cust_table.rows.size(); ++r) {
                    if (cust_table.text(r, c_sp) != sg) continue;
                    const bool is_scale = c_scale >= 0 && cust_table.number(r, c_scale) != 0.0f;
                    const bool reverse = c_rev >= 0 && cust_table.number(r, c_rev) != 0.0f;
                    const bool discrete = c_disc >= 0 && cust_table.number(r, c_disc) != 0.0f;
                    meta << (ci++ ? ",\n" : "")
                         << std::format("    {{\"group\": {}, \"type\": {}, \"name\": {}, \"variables\": {}, "
                                        "\"is_scale\": {}, \"reverse\": {}, \"discrete\": {}}}",
                                        json_escape(cust_table.text(r, c_grp)), json_escape(cust_table.text(r, c_type)),
                                        json_escape(cust_table.text(r, c_name)), json_escape(cust_table.text(r, c_vars)),
                                        is_scale ? "true" : "false", reverse ? "true" : "false",
                                        discrete ? "true" : "false");
                }
            }
            meta << "\n  ]\n}\n";
            std::cout << std::format("exported {} ({} hairs, {} blend shapes, {} clips)\n", sg, hairs.size(),
                                     blend_names.size(), req.clips.size());
            ++exported_count;
        }
    }
    std::cout << exported_count << " species/gender models exported\n";
    return 0;
}

// The sound files (.wav, .mp3) a Galaxies sound (.snd: an IFF naming its
// samples, one picked at random) plays, as their paths in the archives.
std::vector<std::string> sound_samples(TreLibrary& lib, const std::string& snd) {
    std::vector<std::string> out;
    const std::vector<uint8_t> bytes = lib.read(snd);
    std::string run;
    for (const uint8_t b : bytes) {
        if (b >= 0x20 && b < 0x7f) {
            run += char(b);
            continue;
        }
        if (run.size() > 4 && (run.ends_with(".wav") || run.ends_with(".mp3"))) out.push_back(run);
        run.clear();
    }
    return out;
}

// A client effect (.cef: what Galaxies plays for an action, a hit, a heal):
// its particle effects (CPAP: a .prt and how long it plays, s) exported as
// .prt files are, and its sounds' samples (PSND: a .snd) copied out, written
// as <out_dir>/<stem>.cef.json: {"particles": [{"effect": "<prt stem>.json",
// "duration"}], "sounds": ["<sample>.wav"...]} (one of each sound's samples
// each). Its lights and camera shakes are left out. Returns the JSON's name.
std::string export_client_effect(TreLibrary& lib, const std::string& cef, const std::filesystem::path& out_dir) {
    const std::vector<uint8_t> bytes = lib.read(cef);
    const IffNode root = parse_iff_root(bytes);
    if (root.tag != "CLEF") throw std::runtime_error("not a client effect (CLEF)");
    const IffNode* version = root.children.empty() ? nullptr : &root.children.front();
    if (version == nullptr || !version->form) throw std::runtime_error("an empty client effect");
    const auto slashes = [](std::string path) {
        std::replace(path.begin(), path.end(), '\\', '/');
        return path;
    };
    std::string particles;
    std::string sounds;
    for (const IffNode& chunk : version->children) {
        IffReader in(chunk.data);
        if (chunk.tag == "CPAP") {
            const std::string prt = slashes(in.cstring());
            const double duration = in.remaining() >= 4 ? std::clamp(double(in.f32()), 0.1, 30.0) : 2.0;
            if (!lib.contains(prt)) {
                std::cerr << cef << ": no " << prt << "\n";
                continue;
            }
            const std::string json = export_particle_effect(lib, prt, out_dir, std::cout);
            particles += std::format("{}{{\"effect\": {}, \"duration\": {}}}", particles.empty() ? "" : ", ",
                                     json_escape(json), duration);
        } else if (chunk.tag == "PSND") {
            const std::string snd = slashes(in.cstring());
            if (!lib.contains(snd)) {
                std::cerr << cef << ": no " << snd << "\n";
                continue;
            }
            for (const std::string& sample : sound_samples(lib, snd)) {
                const std::string path = slashes(sample);
                if (!lib.contains(path)) continue;
                const std::string name = std::filesystem::path(path).filename().string();
                const std::vector<uint8_t> data = lib.read(path);
                std::ofstream(out_dir / name, std::ios::binary)
                    .write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
                sounds += (sounds.empty() ? "" : ", ") + json_escape(name);
                break;
            }
        }
    }
    const std::string name = std::filesystem::path(cef).stem().string() + ".cef.json";
    std::ofstream(out_dir / name) << "{\"particles\": [" << particles << "], \"sounds\": [" << sounds << "]}\n";
    return name;
}

// Galaxies effects not placed in any town (an entertainer's stage effects, a
// cantina's disco ball, what an action plays): a particle effect (.prt) as
// <out_dir>/<stem>.json and its textures, as the towns' (particle_export.h);
// a client effect (.cef) as <out_dir>/<stem>.cef.json (export_client_effect);
// a model (.apt, .lod, .msh) as <out_dir>/<stem>.gltf, as a town's props.
int cmd_export_effects(const std::vector<std::string>& args) {
    if (args.size() < 3) {
        std::cerr << "usage: swgtool export-effects <dir> <out_dir> <path.prt|path.cef|path.apt>...\n";
        return 2;
    }
    TreLibrary lib(args[0]);
    const std::filesystem::path out_dir(args[1]);
    std::filesystem::create_directories(out_dir);
    int failed = 0;
    for (size_t i = 2; i < args.size(); ++i) {
        try {
            if (std::filesystem::path(args[i]).extension() == ".prt") {
                std::cout << export_particle_effect(lib, args[i], out_dir, std::cout) << "\n";
                continue;
            }
            if (std::filesystem::path(args[i]).extension() == ".cef") {
                std::cout << export_client_effect(lib, args[i], out_dir) << "\n";
                continue;
            }
            const std::string name = std::filesystem::path(args[i]).stem().string();
            Gltf gltf;
            GltfAssets assets(lib, gltf, out_dir, std::cout);
            gltf.nodes.push_back({.name = name, .mesh = assets.add_static_mesh(load_static_appearance(lib, args[i]), name)});
            gltf.scene_nodes = {0};
            gltf.write(out_dir / (name + ".gltf"));
            std::cout << name << ".gltf\n";
        } catch (const std::exception& error) {
            std::cerr << args[i] << ": " << error.what() << "\n";
            ++failed;
        }
    }
    return failed == 0 ? 0 : 1;
}

// Galaxies' personal vehicles (the speeder bike, the swoop, the
// landspeeders, the BARC speeder): each one's most detailed mesh as a glTF
// with its hardpoints, into <out_dir>/<id>/<id>.gltf, and its box printed
// (min, max: game space) for its class file's Bounds.
int cmd_export_vehicles(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << "usage: swgtool export-vehicles <dir> <out_dir>\n";
        return 2;
    }
    TreLibrary lib(args[0]);
    const std::filesystem::path out_root(args[1]);
    struct VehicleEntry {
        const char* id;
        const char* lod;
        // Authored nose to -Z, unlike the rest (the XP-34 convertible: ridden
        // tail first until 2026-12-05): turned half round about Y.
        bool turn = false;
    };
    const VehicleEntry vehicles[] = {
        {"swg_speeder_bike", "appearance/lod/speeder_bike.lod"},
        {"swg_swoop_bike", "appearance/lod/swoop_bike.lod"},
        {"swg_landspeeder_x34", "appearance/lod/landspeeder_luke.lod"},
        {"swg_landspeeder_av21", "appearance/lod/landspeeder_av21.lod"},
        {"swg_landspeeder_xp34", "appearance/lod/landspeeder_xp34_convertible.lod", true},
        {"swg_barc_speeder", "appearance/lod/clone_barc_speeder.lod"},
    };
    size_t count = 0;
    for (const auto& v : vehicles) {
        if (!lib.contains(v.lod)) {
            std::cerr << "no " << v.lod << "\n";
            continue;
        }
        try {
            const std::string mesh_path = "appearance/" + lod_highest_detail(lib.read(v.lod));
            StaticMesh sm = parse_static_mesh(lib.read(mesh_path));
            if (v.turn) {
                const auto half_turn = [](Vec3& p) { p = Vec3{-p.x, p.y, -p.z}; };
                for (StaticMesh::Part& part : sm.parts) {
                    for (Vec3& p : part.positions) half_turn(p);
                    for (Vec3& n : part.normals) half_turn(n);
                }
                for (Hardpoint& hp : sm.hardpoints) {
                    hp.transform.at(0, 3) = -hp.transform.at(0, 3);
                    hp.transform.at(2, 3) = -hp.transform.at(2, 3);
                }
            }
            const std::filesystem::path dir = out_root / v.id;
            std::filesystem::create_directories(dir);
            Gltf gltf;
            std::ostringstream log;
            GltfAssets assets(lib, gltf, dir, log);
            const int mesh_idx = assets.add_static_mesh(sm, v.id);
            Gltf::Node root_node{.name = v.id, .mesh = mesh_idx};
            std::string hardpoints;
            for (const Hardpoint& hp : sm.hardpoints) {
                const Mat4 m = to_gltf(hp.transform);
                const int hp_node = int(gltf.nodes.size());
                gltf.nodes.push_back({.name = "hp_" + hp.name,
                                      .translation = Vec3{m.at(0, 3), m.at(1, 3), m.at(2, 3)}});
                root_node.children.push_back(hp_node);
                hardpoints += std::format(" {} ({:.2f} {:.2f} {:.2f})", hp.name, m.at(0, 3), m.at(1, 3), m.at(2, 3));
            }
            const int root_idx = int(gltf.nodes.size());
            gltf.nodes.push_back(std::move(root_node));
            gltf.scene_nodes = {root_idx};
            gltf.write(dir / (std::string(v.id) + ".gltf"));
            std::cout << std::format("{}: {}{}\n", v.id, mesh_path, hardpoints);
            ++count;
        } catch (const std::exception& e) {
            std::cerr << "skipping vehicle " << v.id << ": " << e.what() << "\n";
        }
    }
    std::cout << count << " vehicles\n";
    return count > 0 ? 0 : 1;
}

// Jump to Lightspeed's player ships, as chassis (docs/SHIPS.md Part 7):
// each one's body, pieces and cockpit as glTF with a JSON sidecar, into
// <out_dir>/<id>/ (swg/ship_export.h).
int cmd_export_ships(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << "usage: swgtool export-ships <dir> <out_dir> [--only <id>]...\n";
        return 2;
    }
    std::set<std::string> only;
    for (size_t i = 2; i + 1 < args.size(); ++i) {
        if (args[i] == "--only") only.insert(args[++i]);
    }
    TreLibrary lib(args[0]);
    size_t count = 0, failed = 0;
    for (const ShipExportEntry& ship : galaxies_player_ships()) {
        if (!only.empty() && !only.contains(ship.id)) continue;
        try {
            export_ship(lib, ship, args[1], std::cout);
            ++count;
        } catch (const std::exception& e) {
            std::cerr << "skipping ship " << ship.id << ": " << e.what() << "\n";
            ++failed;
        }
    }
    std::cout << count << " ships\n";
    return failed == 0 && count > 0 ? 0 : 1;
}

// A rock's trunk from its drawn mesh, for the rocks whose appearance has no
// collision extent (most of Galaxies' boulders: you walked and shot through
// them). The mesh cut across at `at` m up: the circle of the cut's area
// (its outline's, each piece of it turned the way its triangle faces), no
// wider than the cut reaches. {radius, height}; {0, 0} if nothing's cut there.
std::pair<float, float> drawn_trunk(const StaticMesh& mesh, float at) {
    double area2 = 0;  // twice the cut's area, signed
    float widest = 0, top = 0;
    for (const StaticMesh::Part& part : mesh.parts) {
        for (const Vec3& v : part.positions) top = std::max(top, v.y);
        for (size_t t = 0; t + 2 < part.indices.size(); t += 3) {
            const Vec3 p[3] = {part.positions[part.indices[t]], part.positions[part.indices[t + 1]],
                               part.positions[part.indices[t + 2]]};
            std::array<float, 2> cut[2];
            int n = 0;
            for (int e = 0; e < 3 && n < 2; ++e) {
                const Vec3 a = p[e], b = p[(e + 1) % 3];
                if ((a.y < at) == (b.y < at)) continue;
                const float s = (at - a.y) / (b.y - a.y);
                cut[n++] = {a.x + (b.x - a.x) * s, a.z + (b.z - a.z) * s};
            }
            if (n < 2) continue;
            for (const auto& c : cut) widest = std::max(widest, std::hypot(c[0], c[1]));
            // The triangle's facing across the cut decides which way it runs.
            const Vec3 u = p[1] - p[0], w = p[2] - p[0];
            const float nx = u.y * w.z - u.z * w.y, nz = u.x * w.y - u.y * w.x;
            const float dx = cut[1][0] - cut[0][0], dz = cut[1][1] - cut[0][1];
            const float sign = dx * nz - dz * nx >= 0 ? 1.0f : -1.0f;
            area2 += sign * (double(cut[0][0]) * cut[1][1] - double(cut[1][0]) * cut[0][1]);
        }
    }
    if (widest <= 0) return {0.0f, 0.0f};
    const float round = float(std::sqrt(std::abs(area2) * 0.5 / 3.14159265358979));
    return {std::min(widest, round), top};
}

// A planet's flora (Galaxies' procedural ground cover: trees, bushes, rocks,
// grass), for a terrain baked before: on the bake's own grid (its JSON's),
// which flora grows at each sample, and what each family is made of.
//   <prefix>.flora       4 bytes a sample (collidable, non-collidable,
//                        radial, far radial): an index into that kind's
//                        entries in <prefix>.flora.json, 255 for none
//   <prefix>.flora.json  the kinds' placement and entries (a family, its
//                        density, its children: models or sprites)
//   <prefix>_flora/      the models (glTF) and the sprites' textures (PNG)
int cmd_export_flora(const std::vector<std::string>& args) {
    const std::string trn = option(args, "--trn");
    if (args.size() < 2 || trn.empty()) {
        std::cerr << "usage: swgtool export-flora <dir> <bake_prefix> --trn <path.trn> [--trails <hub.ini>]...\n";
        return 2;
    }
    const std::filesystem::path prefix = args[1];
    std::ifstream meta_in(prefix.string() + ".json");
    if (!meta_in) {
        std::cerr << "no " << prefix.string() << ".json: bake the terrain first\n";
        return 1;
    }
    const std::string meta((std::istreambuf_iterator<char>(meta_in)), {});
    const auto number = [&](const char* key) {
        const std::string tag = std::string("\"") + key + "\":";
        const size_t at = meta.find(tag);
        if (at == std::string::npos) throw std::runtime_error(std::string("bake JSON lacks ") + key);
        return std::stod(meta.substr(at + tag.size()));
    };
    const int samples = int(number("samples"));
    const double spacing = number("spacing");
    const double cx = number("origin_x") + spacing * (samples - 1) * 0.5;
    const double cz = number("origin_z") + spacing * (samples - 1) * 0.5;

    TreLibrary library(args[0]);
    const ProceduralTerrain terrain = parse_procedural_terrain(library.read(trn));
    std::cerr << std::format("{}: {} flora families, {} radial, {} entries\n", trn, terrain.flora_families.size(),
                             terrain.radial_families.size(), terrain.flora_entries.size());
    const TerrainGrid grid = bake_terrain(terrain, cx, cz, samples, spacing);

    // Each kind's entries, numbered from 0 (255: none).
    std::array<std::vector<size_t>, flora_kinds> kind_entries;
    std::vector<int> local(terrain.flora_entries.size(), 255);
    for (size_t e = 0; e < terrain.flora_entries.size(); ++e) {
        auto& list = kind_entries[size_t(terrain.flora_entries[e].kind)];
        if (list.size() >= 255) throw std::runtime_error("more than 254 flora entries of a kind");
        local[e] = int(list.size());
        list.push_back(e);
    }
    std::vector<uint8_t> out(size_t(samples) * size_t(samples) * flora_kinds, 255);
    for (size_t i = 0; i < size_t(samples) * size_t(samples); ++i) {
        for (size_t k = 0; k < flora_kinds; ++k) {
            const int16_t e = grid.flora[k][i];
            if (e >= 0) out[i * flora_kinds + k] = uint8_t(local[size_t(e)]);
        }
    }
    // Nothing grows within flora_clearance of a town's buildings and props
    // (the city export's, if it's been made: export the city first), nor in
    // their rooms. Looked for on a coarse grid first, then sample by sample
    // where something's near.
    const double origin_x = number("origin_x"), origin_z = number("origin_z");
    constexpr double flora_clearance = 4.0;
    size_t cleared = 0;
    std::shared_ptr<const swbfo::core::World> world;
    if (std::filesystem::exists(swbfo::core::map_collision_path(prefix))) {
        world = swbfo::core::load_world(prefix);
        const int step = 8;  // samples a coarse cell
        const double coarse_reach = step * spacing * 0.75 + flora_clearance;
        for (int r0 = 0; r0 < samples; r0 += step) {
            for (int c0 = 0; c0 < samples; c0 += step) {
                const double mid_x = origin_x + (c0 + step * 0.5) * spacing;
                const double mid_z = origin_z + (r0 + step * 0.5) * spacing;
                if (!world->near_structure({-mid_x, 0, mid_z}, coarse_reach)) continue;
                for (int r = r0; r < std::min(samples, r0 + step); ++r) {
                    for (int c = c0; c < std::min(samples, c0 + step); ++c) {
                        uint8_t* at = &out[(size_t(r) * size_t(samples) + size_t(c)) * flora_kinds];
                        if (std::all_of(at, at + flora_kinds, [](uint8_t v) { return v == 255; })) continue;
                        const swbfo::core::Vec3 p{-(origin_x + c * spacing), 0, origin_z + r * spacing};
                        if (world->near_structure(p, flora_clearance)) {
                            std::fill(at, at + flora_kinds, uint8_t(255));
                            ++cleared;
                        }
                    }
                }
            }
        }
    }
    // Nor where the terrain's taken away, hidden or a lid (export-city's
    // holes: a town's rooms, a bunker's, a cave's), nor near it: the
    // clearance above is measured from walls, and a big room's middle is
    // farther than that from any (the Skaak Tipper hideout's domes on
    // Naboo, 34 m across, where the beach ran through them under its
    // holes: trees and grass stood in the rooms, bug report 395). The reach
    // takes in where a sample's ground cover grows (swg_flora.gd): anywhere
    // in the tiles it's the nearest sample to, 0.45 of a tile from their
    // middles; trees and rocks, grown below, are looked at where each stands.
    std::vector<uint8_t> holed;
    size_t unholed = 0;
    if (const std::filesystem::path holes = prefix.string() + ".holes"; std::filesystem::exists(holes)) {
        double tile = 0;
        for (size_t k = 1; k < 3; ++k) tile = std::max(tile, double(terrain.flora_placement[k].tile_size));
        const double reach = spacing * std::numbers::sqrt2 * 0.5 + 0.45 * tile + 0.5;
        holed = samples_near_holes(swbfo::core::load_terrain_hole_patches(holes), samples, spacing, origin_x, origin_z,
                                   reach);
        for (size_t i = 0; i < holed.size(); ++i) {
            if (!holed[i]) continue;
            uint8_t* at = &out[i * flora_kinds];
            if (std::any_of(at, at + flora_kinds, [](uint8_t v) { return v != 255; })) ++unholed;
            std::fill(at, at + flora_kinds, uint8_t(255));
        }
        std::cerr << std::format("  {} samples cleared within {:.1f} m of the terrain's holes\n", unholed, reach);
    }
    // Nor on the bed of a trail with Flora = no (a pad levelled for a ship
    // in a wood: Dathomir's Trade Outpost).
    std::vector<TerrainTrail> bare;
    for (TerrainTrail& t : read_trails(options(args, "--trails"))) {
        if (!t.flora) bare.push_back(std::move(t));
    }
    size_t bared = 0;
    for (const TerrainTrail& t : bare) {
        const double half = trail_bed_half(t, spacing);
        double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
        for (const auto& p : t.points) x0 = std::min(x0, p[0]), x1 = std::max(x1, p[0]), z0 = std::min(z0, p[1]), z1 = std::max(z1, p[1]);
        const int c0 = std::max(0, int(std::ceil((x0 - half - origin_x) / spacing)));
        const int c1 = std::min(samples - 1, int(std::floor((x1 + half - origin_x) / spacing)));
        const int r0 = std::max(0, int(std::ceil((z0 - half - origin_z) / spacing)));
        const int r1 = std::min(samples - 1, int(std::floor((z1 + half - origin_z) / spacing)));
        for (int r = r0; r <= r1; ++r) {
            for (int c = c0; c <= c1; ++c) {
                if (trail_distance(t, origin_x + c * spacing, origin_z + r * spacing) > half) continue;
                uint8_t* at = &out[(size_t(r) * size_t(samples) + size_t(c)) * flora_kinds];
                if (std::any_of(at, at + flora_kinds, [](uint8_t v) { return v != 255; })) ++bared;
                std::fill(at, at + flora_kinds, uint8_t(255));
            }
        }
    }
    std::array<size_t, flora_kinds> covered{};
    for (size_t i = 0; i < out.size(); ++i) {
        if (out[i] != 255) ++covered[i % flora_kinds];
    }
    std::ofstream flora_file(prefix.string() + ".flora", std::ios::binary);
    flora_file.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));

    // The models and sprites.
    const std::filesystem::path dir = prefix.string() + "_flora";
    std::filesystem::create_directories(dir);
    std::map<std::string, std::string> models;   // appearance -> glTF file ("" if it failed)
    std::map<std::string, std::pair<std::string, double>> sprites;  // shader -> (PNG, height / width)
    const auto model_of = [&](const std::string& appearance) -> std::string {
        if (const auto it = models.find(appearance); it != models.end()) return it->second;
        std::string file;
        try {
            const StaticMesh mesh = load_static_appearance(library, "appearance/" + appearance);
            const std::string name = std::filesystem::path(appearance).stem().string();
            Gltf gltf;
            std::ostringstream detail;
            GltfAssets assets(library, gltf, dir, detail);
            const int mesh_index = assets.add_static_mesh(mesh, name);
            gltf.nodes.push_back({.name = name, .mesh = mesh_index});
            gltf.scene_nodes = {0};
            file = name + ".gltf";
            gltf.write(dir / file);
        } catch (const std::exception& e) {
            std::cerr << "  model " << appearance << ": " << e.what() << "\n";
        }
        return models[appearance] = file;
    };
    const auto sprite_of = [&](const std::string& shader) -> std::pair<std::string, double> {
        if (const auto it = sprites.find(shader); it != sprites.end()) return it->second;
        std::pair<std::string, double> got{"", 1.0};
        try {
            const std::string texture = shader_main_texture(library.read("shader/" + shader + ".sht"));
            if (!texture.empty()) {
                const ImageRgba image = decode_dds(library.read(texture));
                got.first = std::filesystem::path(texture).stem().string() + ".png";
                got.second = image.width > 0 ? double(image.height) / double(image.width) : 1.0;
                write_png(dir / got.first, image);
            }
        } catch (const std::exception& e) {
            std::cerr << "  sprite " << shader << ": " << e.what() << "\n";
        }
        return sprites[shader] = got;
    };

    static constexpr const char* kind_names[] = {"collidable", "non_collidable", "radial", "far_radial"};
    std::string json = "{\n  \"source\": " + json_escape(trn) + ",\n  \"spacing\": " + std::format("{}", spacing) +
                       ",\n  \"samples\": " + std::to_string(samples) + ",\n  \"dir\": " +
                       json_escape(dir.filename().string()) +
                       ",\n  \"format\": \"uint8 x 4 per sample (collidable, non_collidable, radial, far_radial): an "
                       "index into that kind's entries, 255 none; row-major, rows along +Z, the bake's grid\",\n"
                       "  \"kinds\": [";
    size_t model_count = 0, sprite_count = 0;
    for (size_t k = 0; k < flora_kinds; ++k) {
        const FloraPlacement& p = terrain.flora_placement[k];
        json += std::format("{}\n    {{\"kind\": \"{}\", \"min_distance\": {}, \"max_distance\": {}, \"tile_size\": {}, "
                            "\"tile_border\": {}, \"seed\": {}, \"samples\": {}, \"entries\": [",
                            k ? "," : "", kind_names[k], p.min_distance, p.max_distance, p.tile_size, p.tile_border,
                            p.seed, covered[k]);
        bool first_entry = true;
        for (const size_t e : kind_entries[k]) {
            const FloraEntry& entry = terrain.flora_entries[e];
            std::string children;
            std::string name;
            bool floats = false;
            if (k < 2) {
                if (const FloraFamily* f = terrain.flora_family(entry.family)) {
                    name = f->name;
                    floats = f->floats;
                    for (const FloraFamily::Child& c : f->children) {
                        const std::string model = model_of(c.appearance);
                        if (model.empty()) continue;
                        ++model_count;
                        children += std::format(
                            "{}{{\"model\": {}, \"weight\": {}, \"sway\": {}, \"displacement\": {}, \"period\": {}, "
                            "\"align\": {}, \"min_scale\": {}, \"max_scale\": {}}}",
                            children.empty() ? "" : ", ", json_escape(model), c.weight, c.sway ? "true" : "false",
                            c.displacement, c.period, c.align_to_terrain ? "true" : "false",
                            c.scale ? c.min_scale : 1.0f, c.scale ? c.max_scale : 1.0f);
                    }
                }
            } else if (const RadialFamily* f = terrain.radial_family(entry.family)) {
                name = f->name;
                for (const RadialFamily::Child& c : f->children) {
                    const auto [png, aspect] = sprite_of(c.shader);
                    if (png.empty()) continue;
                    ++sprite_count;
                    children += std::format(
                        "{}{{\"texture\": {}, \"aspect\": {}, \"weight\": {}, \"min_size\": {}, \"max_size\": {}, "
                        "\"sway\": {}, \"displacement\": {}, \"period\": {}, \"align\": {}, \"plus\": {}}}",
                        children.empty() ? "" : ", ", json_escape(png), aspect, c.weight, c.min_size, c.max_size,
                        c.sway ? "true" : "false", c.displacement, c.period, c.align_to_terrain ? "true" : "false",
                        c.plus_shape ? "true" : "false");
                }
            }
            json += std::format("{}\n      {{\"family\": {}, \"name\": {}, \"density\": {}, \"floats\": {}, \"children\": [{}]}}",
                                first_entry ? "" : ",", entry.family, json_escape(name), entry.density,
                                floats ? "true" : "false", children);
            first_entry = false;
        }
        json += "\n    ]}";
    }
    json += "\n  ]\n}\n";
    std::ofstream(prefix.string() + ".flora.json", std::ios::binary) << json;

    // The collidable kind (trees, rocks), grown: on a grid of tiles of its
    // tile size, a tile takes its sample's entry (none on water: floating
    // families), and grows one of its children (by weight) with the entry's
    // density for a chance, somewhere in the tile, scaled between the
    // child's least and most. The randomness is the tile's (a hash of its
    // coordinates and the kind's seed). ASSUMPTION: Galaxies' own placement
    // isn't known. Each model's trunk is its collision extent's (the second
    // extent of its appearance: Galaxies' own), the part below 2 m: its
    // widest there; without one, nothing to collide with.
    swbfo::core::FloraTrunks trunks;
    {
        std::map<std::string, uint8_t> model_index;  // glTF -> trunks.models
        AppearanceCollisions collisions(library);
        size_t solid_models = 0;
        const auto trunk_model = [&](const std::string& appearance) -> int {
            const std::string gltf = model_of(appearance);
            if (gltf.empty()) return -1;
            if (const auto it = model_index.find(gltf); it != model_index.end()) return it->second;
            if (trunks.models.size() >= 255) return -1;
            swbfo::core::FloraTrunks::Model m{.name = gltf};
            try {
                const AppearanceCollision c = collisions.load("appearance/" + appearance);
                float low_r = 0, any_r = 0, top = 0;
                for (const auto& tri : c.solids) {
                    for (const Vec3& v : tri) {
                        const float r = std::hypot(v.x, v.z);
                        any_r = std::max(any_r, r);
                        top = std::max(top, v.y);
                        if (v.y <= 2.0f) low_r = std::max(low_r, r);
                    }
                }
                if (!c.solids.empty()) {
                    m.radius = std::min(4.0f, low_r > 0 ? low_r : any_r);
                    m.height = std::max(top, 0.5f);
                    ++solid_models;
                }
            } catch (const std::exception& e) {
                std::cerr << "  collision " << appearance << ": " << e.what() << "\n";
            }
            // A rock without one: its drawn shape, cut at a body's middle
            // (1 m up, or halfway up a lower one), so it's cover. (Bushes,
            // ferns and the like without one stay walked through.)
            if (m.radius <= 0 && std::filesystem::path(appearance).stem().string().find("rock") != std::string::npos) {
                try {
                    const StaticMesh mesh = load_static_appearance(library, "appearance/" + appearance);
                    float top = 0;
                    for (const StaticMesh::Part& p : mesh.parts)
                        for (const Vec3& v : p.positions) top = std::max(top, v.y);
                    const auto [radius, height] = drawn_trunk(mesh, std::min(1.0f, top * 0.5f));
                    if (radius > 0) {
                        m.radius = std::min(4.0f, radius);
                        m.height = std::max(height, 0.5f);
                        ++solid_models;
                        std::cout << std::format("  {}: drawn trunk r {:.2f} h {:.2f}\n", gltf, m.radius, m.height);
                    }
                } catch (const std::exception& e) {
                    std::cerr << "  drawn trunk " << appearance << ": " << e.what() << "\n";
                }
            }
            const uint8_t index = uint8_t(trunks.models.size());
            trunks.models.push_back(m);
            return model_index[gltf] = index;
        };
        struct Child {
            int model;
            double weight, min_scale, max_scale;
        };
        std::vector<std::vector<Child>> children_of(kind_entries[0].size());
        for (size_t le = 0; le < kind_entries[0].size(); ++le) {
            const FloraEntry& entry = terrain.flora_entries[kind_entries[0][le]];
            const FloraFamily* f = terrain.flora_family(entry.family);
            if (f == nullptr || f->floats) continue;
            for (const FloraFamily::Child& c : f->children) {
                const int m = trunk_model(c.appearance);
                if (m < 0) continue;
                children_of[le].push_back({m, std::max(0.0, double(c.weight)), c.scale ? c.min_scale : 1.0,
                                           c.scale ? c.max_scale : 1.0});
            }
        }
        const FloraPlacement& place = terrain.flora_placement[0];
        const double tile = std::max(0.5, double(place.tile_size));
        const double extent = spacing * (samples - 1);
        trunks.cell = 96;
        trunks.cell_x0 = int(std::floor(origin_x / trunks.cell));
        trunks.cell_z0 = int(std::floor(origin_z / trunks.cell));
        trunks.cells_w = int(std::ceil((origin_x + extent) / trunks.cell)) - trunks.cell_x0;
        trunks.cells_h = int(std::ceil((origin_z + extent) / trunks.cell)) - trunks.cell_z0;
        std::vector<std::vector<swbfo::core::FloraTrunks::Instance>> cells(size_t(trunks.cells_w) *
                                                                            size_t(trunks.cells_h));
        const uint64_t seed = uint64_t(uint32_t(place.seed));
        const auto roll = [seed](int64_t tx, int64_t tz, uint64_t n) {
            uint64_t h = uint64_t(tx) * 0x9E3779B97F4A7C15ull ^ uint64_t(tz) * 0xC2B2AE3D27D4EB4Full ^
                         seed * 0x165667B19E3779F9ull ^ n * 0xD6E8FEB86659FD93ull;
            h ^= h >> 30;
            h *= 0xBF58476D1CE4E5B9ull;
            h ^= h >> 27;
            h *= 0x94D049BB133111EBull;
            h ^= h >> 31;
            return double(h >> 11) / double(1ull << 53);
        };
        size_t trees_cleared = 0, trees_bared = 0;
        const int64_t tx0 = int64_t(std::ceil(origin_x / tile)), tx1 = int64_t(std::floor((origin_x + extent) / tile)) - 1;
        const int64_t tz0 = int64_t(std::ceil(origin_z / tile)), tz1 = int64_t(std::floor((origin_z + extent) / tile)) - 1;
        for (int64_t tz = tz0; tz <= tz1; ++tz) {
            for (int64_t tx = tx0; tx <= tx1; ++tx) {
                const double cx = (double(tx) + 0.5) * tile, cz = (double(tz) + 0.5) * tile;
                const int c = int(std::lround((cx - origin_x) / spacing)), r = int(std::lround((cz - origin_z) / spacing));
                if (c < 0 || r < 0 || c >= samples || r >= samples) continue;
                const uint8_t le = out[(size_t(r) * size_t(samples) + size_t(c)) * flora_kinds];
                if (le == 255 || children_of[le].empty()) continue;
                if (roll(tx, tz, 0) >= terrain.flora_entries[kind_entries[0][le]].density) continue;
                const std::vector<Child>& kids = children_of[le];
                double total = 0;
                for (const Child& k : kids) total += k.weight;
                double at = roll(tx, tz, 1) * total;
                const Child* pick = &kids.back();
                for (const Child& k : kids) {
                    at -= k.weight;
                    if (at < 0) {
                        pick = &k;
                        break;
                    }
                }
                const double x = cx + (roll(tx, tz, 2) - 0.5) * tile * 0.9;
                const double z = cz + (roll(tx, tz, 3) - 0.5) * tile * 0.9;
                // A tile's sample may be clear of a building while its tree,
                // grown anywhere in the tile, stands in it (Naboo's pirate
                // bunker had one over the ramp down to its rooms).
                if (world && world->near_structure({-x, 0, z}, flora_clearance)) {
                    ++trees_cleared;
                    continue;
                }
                // Nor by the terrain's holes (where it stands: its nearest sample).
                if (!holed.empty()) {
                    const long hc = std::lround((x - origin_x) / spacing), hr = std::lround((z - origin_z) / spacing);
                    if (hc >= 0 && hr >= 0 && hc < samples && hr < samples && holed[size_t(hr) * size_t(samples) + size_t(hc)]) {
                        ++trees_cleared;
                        continue;
                    }
                }
                const double scale = pick->min_scale + (pick->max_scale - pick->min_scale) * roll(tx, tz, 4);
                // Nor one whose trunk reaches onto a bare trail's bed.
                const double trunk = trunks.models[size_t(pick->model)].radius * scale;
                if (std::any_of(bare.begin(), bare.end(), [&](const TerrainTrail& t) {
                        return trail_distance(t, x, z) < trail_bed_half(t, spacing) + trunk;
                    })) {
                    ++trees_bared;
                    continue;
                }
                const int i = int(std::floor(x / trunks.cell)) - trunks.cell_x0;
                const int j = int(std::floor(z / trunks.cell)) - trunks.cell_z0;
                if (i < 0 || j < 0 || i >= trunks.cells_w || j >= trunks.cells_h) continue;
                const auto local_of = [&](double v, int cell0) {
                    return uint16_t(std::clamp(std::lround((v / trunks.cell - cell0) * 65535.0), 0l, 65535l));
                };
                cells[size_t(j) * size_t(trunks.cells_w) + size_t(i)].push_back(
                    {local_of(x, trunks.cell_x0 + i), local_of(z, trunks.cell_z0 + j), uint8_t(pick->model),
                     uint8_t(std::clamp(std::lround(scale * 64.0), 1l, 255l))});
            }
        }
        trunks.offsets.push_back(0);
        for (const auto& cell : cells) {
            trunks.instances.insert(trunks.instances.end(), cell.begin(), cell.end());
            trunks.offsets.push_back(uint32_t(trunks.instances.size()));
        }
        swbfo::core::save_flora_trunks(swbfo::core::flora_trunks_path(prefix), trunks);
        std::cerr << std::format("  {} trees and rocks ({} models, {} with a trunk), {} samples and {} trees "
                                 "cleared near buildings, {} samples and {} trees on bare trails -> {}\n",
                                 trunks.instances.size(), trunks.models.size(), solid_models, cleared, trees_cleared,
                                 bared, trees_bared, swbfo::core::flora_trunks_path(prefix).string());
        for (const auto& m : trunks.models) {
            std::cerr << std::format("    {:44} trunk {:.2f} m, {:.1f} m high\n", m.name, m.radius, m.height);
        }
    }
    for (size_t k = 0; k < flora_kinds; ++k) {
        std::cerr << std::format("  {:>14}: {:5.1f}% of the ground, {} entries\n", kind_names[k],
                                 100.0 * double(covered[k]) / double(grid.heights.size()), kind_entries[k].size());
    }
    std::cerr << std::format("{} models, {} sprites -> {}\n", models.size(), sprites.size(), dir.string());
    (void)model_count;
    (void)sprite_count;
    return 0;
}

int cmd_export_items(const std::vector<std::string>& args) {
    if (args.size() < 2) {
        std::cerr << usage;
        return 2;
    }
    const std::filesystem::path out_root(args[1]);
    TreLibrary lib(args[0]);

    // The weapons: every catalog weapon naming its Galaxies object
    // (Template), exported from the model that object shows, the way
    // Galaxies picks it (a "_combined" gun with its scope and stock). And
    // the instruments, the same way: held in the right hand as a weapon is
    // (Galaxies' hold_r), or standing on the floor (the organs).
    std::string catalog_path = option(args, "--catalog");
    if (catalog_path.empty()) catalog_path = "game/items/swg_catalog.ini";
    const std::vector<std::string> only = options(args, "--only");
    swbfo::core::ItemCatalog catalog;
    catalog.load(catalog_path);
    ObjectTemplates templates(lib);

    size_t weapon_count = 0;
    for (const swbfo::core::ItemDef& w : catalog.all()) {
        if (w.swg_template.empty() ||
            (w.kind != swbfo::core::ItemKind::weapon && w.kind != swbfo::core::ItemKind::instrument)) {
            continue;
        }
        if (!only.empty() && std::find(only.begin(), only.end(), w.id) == only.end()) continue;
        if (!lib.contains(w.swg_template)) {
            std::cerr << "skipping weapon " << w.id << ": no " << w.swg_template << "\n";
            continue;
        }
        try {
            const std::string appearance = templates.shared(w.swg_template).appearance;
            if (appearance.empty()) throw std::runtime_error(w.swg_template + " names no appearance");
            StaticMesh sm = load_static_appearance(lib, appearance);
            std::cout << std::format("{:28} {}\n", w.id, appearance);
            if (w.model_forward != 0) {
                // Melee weapons stand along Y in Galaxies; the guns, and the
                // hold point, lie forward along +Z. A quarter turn about X
                // lays the +Y (or -Y) end forward.
                const float s = float(w.model_forward);
                const auto lay_forward = [s](Vec3& v) { v = Vec3{v.x, -s * v.z, s * v.y}; };
                for (StaticMesh::Part& part : sm.parts) {
                    for (Vec3& p : part.positions) lay_forward(p);
                    for (Vec3& n : part.normals) lay_forward(n);
                }
                for (Hardpoint& hp : sm.hardpoints) {
                    Vec3 at{0, hp.transform.at(1, 3), hp.transform.at(2, 3)};
                    lay_forward(at);
                    hp.transform.at(1, 3) = at.y;
                    hp.transform.at(2, 3) = at.z;
                }
            }
            const std::filesystem::path dir = out_root / std::filesystem::path(w.model_path).parent_path();
            std::filesystem::create_directories(dir);
            Gltf gltf;
            std::ostringstream log;
            GltfAssets assets(lib, gltf, dir, log);
            const int mesh_idx = assets.add_static_mesh(sm, w.id);
            Gltf::Node root_node{.name = w.id, .mesh = mesh_idx};
            for (const Hardpoint& hp : sm.hardpoints) {
                const Mat4 m = to_gltf(hp.transform);
                const int hp_node = int(gltf.nodes.size());
                gltf.nodes.push_back({.name = "hp_" + hp.name,
                                      .translation = Vec3{m.at(0, 3), m.at(1, 3), m.at(2, 3)}});
                root_node.children.push_back(hp_node);
            }
            if (w.model_add_muzzle) {
                // The middle of its frontmost 2 cm.
                std::vector<Vec3> points;
                for (const StaticMesh::Part& part : sm.parts) {
                    for (const Vec3& p : part.positions) points.push_back(to_gltf(p));
                }
                float front = -1e9f;
                for (const Vec3& p : points) front = std::max(front, p.z);
                float x = 0, y = 0;
                int count = 0;
                for (const Vec3& p : points) {
                    if (p.z < front - 0.02f) continue;
                    x += p.x;
                    y += p.y;
                    ++count;
                }
                if (count > 0) {
                    root_node.children.push_back(int(gltf.nodes.size()));
                    gltf.nodes.push_back(
                        {.name = "hp_muzzle", .translation = Vec3{x / float(count), y / float(count), front}});
                }
            }
            const int root_idx = int(gltf.nodes.size());
            gltf.nodes.push_back(std::move(root_node));
            gltf.scene_nodes = {root_idx};
            gltf.write(out_root / w.model_path);
            ++weapon_count;
        } catch (const std::exception& e) {
            std::cerr << "skipping weapon " << w.id << ": " << e.what() << "\n";
        }
    }

    // Held props (game/items/held_props.ini): the scanner's survey tools, a
    // datapad; things held on the hold point that aren't items, each to
    // props/<Id>/<Id>.gltf, from its object's model (or Appearance's).
    size_t prop_count = 0;
    {
        std::string props_path = option(args, "--props");
        if (props_path.empty()) props_path = "game/items/held_props.ini";
        std::ifstream props_file(props_path);
        if (!props_file) std::cerr << "warning: no " << props_path << "\n";
        std::vector<std::map<std::string, std::string>> props;
        std::string line;
        while (std::getline(props_file, line)) {
            line.erase(0, line.find_first_not_of(" \t\r"));
            line.erase(line.find_last_not_of(" \t\r") + 1);
            if (line.empty() || line[0] == ';') continue;
            if (line == "[prop]") {
                props.emplace_back();
                continue;
            }
            const size_t eq = line.find('=');
            if (eq == std::string::npos || props.empty()) continue;
            std::string key = line.substr(0, eq), value = line.substr(eq + 1);
            key.erase(key.find_last_not_of(" \t") + 1);
            value.erase(0, value.find_first_not_of(" \t"));
            props.back()[key] = value;
        }
        for (auto& prop : props) {
            const std::string id = prop["Id"];
            if (id.empty()) continue;
            if (!only.empty() && std::find(only.begin(), only.end(), id) == only.end()) continue;
            try {
                std::string appearance = prop["Appearance"];
                if (appearance.empty()) {
                    const std::string& object = prop["Template"];
                    if (!lib.contains(object)) throw std::runtime_error("no " + object);
                    appearance = templates.shared(object).appearance;
                    if (appearance.empty()) throw std::runtime_error(object + " names no appearance");
                }
                StaticMesh sm = load_static_appearance(lib, appearance);
                std::cout << std::format("{:28} {}\n", id, appearance);
                const std::filesystem::path dir = out_root / "props" / id;
                std::filesystem::create_directories(dir);
                Gltf gltf;
                std::ostringstream log;
                GltfAssets assets(lib, gltf, dir, log);
                const int mesh_idx = assets.add_static_mesh(sm, id);
                gltf.nodes.push_back({.name = id, .mesh = mesh_idx});
                gltf.scene_nodes = {0};
                gltf.write(dir / (id + ".gltf"));
                ++prop_count;
            } catch (const std::exception& e) {
                std::cerr << "skipping prop " << id << ": " << e.what() << "\n";
            }
        }
    }

    // Worn things: every catalog armor or clothing item naming its Galaxies
    // objects (Template, comma-separated, one for each model its Model lists:
    // biceps and bracers name both sides), fitted to the human body (a
    // species' own clothing, Species = wookiee, to its body's); and
    // every [species_armor] piece, fitted to its species' (a Wookiee's, an
    // Ithorian's). Each exported for both genders to its Model path ({g}: m
    // or f). Galaxies names one gender's model; the other is the same name,
    // _m and _f swapped. --only takes an item id, or a species set's folder
    // (kashyyykian_hunting).
    size_t wearable_count = 0;
    std::ostringstream dummy_log;
    const auto split = [](const std::string& list) {
        std::vector<std::string> out;
        std::stringstream parts(list);
        std::string part;
        while (std::getline(parts, part, ',')) {
            part.erase(0, part.find_first_not_of(" \t"));
            part.erase(part.find_last_not_of(" \t") + 1);
            if (!part.empty()) out.push_back(part);
        }
        return out;
    };
    struct WornJob {
        std::string label;       // an item id, or a species set's folder
        std::string templates;
        std::string models;
        std::string body;        // the body's appearance prefix: hum, wke, ith
    };
    std::vector<WornJob> jobs;
    const auto body_of = [](swbfo::core::Species species) -> std::string {
        return species == swbfo::core::Species::wookiee    ? "wke"
               : species == swbfo::core::Species::ithorian ? "ith"
                                                           : "hum";
    };
    for (const swbfo::core::ItemDef& item : catalog.all()) {
        if (!item.swg_template.empty() &&
            (item.kind == swbfo::core::ItemKind::armor || item.kind == swbfo::core::ItemKind::clothing)) {
            // A species' own clothing (a Wookiee's shirt) on its body.
            jobs.push_back({item.id, item.swg_template, item.model_path,
                            item.species.size() == 1 ? body_of(item.species.front()) : "hum"});
        }
    }
    for (const swbfo::core::SpeciesArmorLook& look : catalog.species_looks()) {
        if (look.swg_template.empty()) continue;
        const std::string body = body_of(look.species);
        jobs.push_back({std::filesystem::path(split(look.model_path).front()).parent_path().filename().string(),
                        look.swg_template, look.model_path, body});
    }
    for (const WornJob& job : jobs) {
        if (!only.empty() && std::find(only.begin(), only.end(), job.label) == only.end()) continue;
        const std::vector<std::string> tpls = split(job.templates);
        const std::vector<std::string> models = split(job.models);
        if (tpls.size() != models.size()) {
            std::cerr << "skipping " << job.label << ": " << tpls.size() << " Template(s) for " << models.size()
                      << " Model(s)\n";
            continue;
        }
        for (size_t i = 0; i < tpls.size(); ++i) {
            if (!lib.contains(tpls[i])) {
                std::cerr << "skipping " << job.label << ": no " << tpls[i] << "\n";
                continue;
            }
            std::string named;
            try {
                named = templates.shared(tpls[i]).appearance;
            } catch (const std::exception& e) {
                std::cerr << "skipping " << job.label << ": " << e.what() << "\n";
                continue;
            }
            for (int g = 0; g < 2; ++g) {
                const char gc = g == 0 ? 'm' : 'f';
                // Its gender's model: the named one with _m/_f swapped (the
                // other gender's, if this one has none).
                std::string sat = named;
                if (sat.size() > 6 && sat.ends_with(".sat") && (sat[sat.size() - 6] == '_')) {
                    sat[sat.size() - 5] = gc;
                    if (!lib.contains(sat)) sat = named;
                }
                const std::string base_sat = "appearance/" + job.body + "_" + gc + ".sat";
                std::string out_rel = models[i];
                for (size_t at; (at = out_rel.find("{g}")) != std::string::npos;) out_rel.replace(at, 3, 1, gc);
                const std::filesystem::path out_path(out_rel);
                if (!lib.contains(sat) || !lib.contains(base_sat)) {
                    std::cerr << "skipping " << job.label << " " << out_rel << ": no " << sat << "\n";
                    continue;
                }
                try {
                    const SkeletalAppearance app = parse_skeletal_appearance(lib.read(sat));
                    if (app.mesh_generators.empty()) continue;
                    CharacterExport req;
                    req.name = out_path.stem().string();
                    req.appearances = {base_sat};
                    req.meshes = app.mesh_generators;
                    req.export_appearance_meshes = false;
                    export_character(lib, req, out_root / out_path.parent_path(), dummy_log);
                    std::cout << std::format("{:28} {:44} {}\n", job.label, out_rel, sat);
                    ++wearable_count;
                } catch (const std::exception& e) {
                    std::cerr << "skipping " << job.label << " " << out_rel << ": " << e.what() << "\n";
                }
            }
        }
    }

    std::cout << std::format("exported {} weapons, {} held props, {} armor/clothing pieces\n", weapon_count, prop_count,
                             wearable_count);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << usage;
        return 2;
    }
    const std::string command = argv[1];
    const std::vector<std::string> args(argv + 2, argv + argc);
    try {
        if (command == "list") {
            return cmd_list(args);
        }
        if (command == "manifest") {
            return cmd_manifest(args);
        }
        if (command == "coverage") {
            return cmd_coverage(args);
        }
        if (command == "verify") {
            return cmd_verify(args);
        }
        if (command == "extract-list") {
            return cmd_extract_list(args);
        }
        if (command == "groups") {
            return cmd_groups(args);
        }
        if (command == "iff") {
            return cmd_iff(args);
        }
        if (command == "iff-check") {
            return cmd_iff_check(args);
        }
        if (command == "export-character") {
            return cmd_export_character(args);
        }
        if (command == "export-species") {
            return cmd_export_species(args);
        }
        if (command == "export-items") {
            return cmd_export_items(args);
        }
        if (command == "export-vehicles") {
            return cmd_export_vehicles(args);
        }
        if (command == "export-ships") {
            return cmd_export_ships(args);
        }
        if (command == "export-effects") {
            return cmd_export_effects(args);
        }
        if (command == "bake-terrain") {
            return cmd_bake_terrain(args);
        }
        if (command == "export-flora") {
            return cmd_export_flora(args);
        }
        if (command == "ground-preview") {
            return cmd_ground_preview(args);
        }
        if (command == "export-water") {
            return cmd_export_water(args);
        }
        if (command == "terrain-trace") {
            return cmd_terrain_trace(args);
        }
        if (command == "pad-check") {
            return cmd_pad_check(args);
        }
        if (command == "export-building") {
            return cmd_export_building(args);
        }
        if (command == "pob-check") {
            return cmd_pob_check(args);
        }
        if (command == "snapshot") {
            return cmd_snapshot(args);
        }
        if (command == "export-structures") {
            return cmd_export_structures(args);
        }
        if (command == "decor-catalog") {
            return cmd_decor_catalog(args);
        }
        if (command == "export-decor") {
            return cmd_export_decor(args);
        }
        if (command == "export-ui-skin") {
            return cmd_export_ui_skin(args);
        }
        if (command == "export-city") {
            return cmd_export_city(args);
        }
        if (command == "export-people") {
            return cmd_export_people(args);
        }
        if (command == "datatable") {
            return cmd_datatable(args);
        }
        if (command == "export-socials") {
            return cmd_export_socials(args);
        }
        if (command == "extract") {
            return cmd_extract(args);
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    std::cerr << usage;
    return 2;
}
