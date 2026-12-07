#include "swbfo/core/resources.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <limits>
#include <sstream>
#include <stdexcept>

#include "swbfo/core/ini.h"

namespace swbfo::core {

namespace {

uint64_t mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

uint64_t hash_text(std::string_view text) {
    uint64_t h = 0xCBF29CE484222325ull;
    for (const char c : text) {
        h ^= uint64_t(uint8_t(std::tolower(static_cast<unsigned char>(c))));
        h *= 0x100000001B3ull;
    }
    return h;
}

double unit(uint64_t h) { return double(h >> 11) * 0x1.0p-53; }

bool same(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

double peak_strength(double px, double pz, double radius, double x, double z) {
    const double dx = x - px;
    const double dz = z - pz;
    return std::exp(-(dx * dx + dz * dz) / (radius * radius));
}

} // namespace

double resource_concentration(const ResourceDef& def, double x, double z) {
    double primary = 0.0;
    if (def.peaks.empty()) {
        primary = peak_strength(def.peak_x, def.peak_z, def.radius, x, z);
    } else {
        for (const ResourcePeak& p : def.peaks) primary = std::max(primary, peak_strength(p.x, p.z, p.radius, x, z));
    }
    const double p1 = double(def.seed % 17) * 0.37;
    const double p2 = double(def.seed % 31) * 0.23;
    const double wave = 0.5 + 0.5 * std::sin(x * 0.022 + p1) * std::cos(z * 0.022 + p2);
    const double ridge = 0.5 + 0.5 * std::sin((x + z) * 0.011 + p2);
    return std::clamp(0.10 + 0.65 * primary + 0.17 * wave + 0.08 * ridge, 0.05, 0.99);
}

double resource_richest(const ResourceDef& def) {
    if (def.peaks.empty()) return resource_concentration(def, def.peak_x, def.peak_z);
    double best = 0.0;
    for (const ResourcePeak& p : def.peaks) best = std::max(best, resource_concentration(def, p.x, p.z));
    return best;
}

std::pair<const ResourceDef*, double> best_resource_at(std::span<const ResourceDef* const> candidates,
                                                       ResourceCategory category, double x, double z) {
    const ResourceDef* best = nullptr;
    double best_c = -1.0;
    for (const ResourceDef* r : candidates) {
        if (r == nullptr || r->category != category) continue;
        const double c = resource_concentration(*r, x, z);
        if (c > best_c) {
            best_c = c;
            best = r;
        }
    }
    return {best, std::max(0.0, best_c)};
}

ScanResult scan_resources(std::span<const ResourceDef* const> candidates, ResourceCategory category, double x,
                          double z, double radius, int grid_n) {
    ScanResult out;
    grid_n = std::clamp(grid_n, 5, 33);
    out.grid_n = grid_n;
    out.step = (2.0 * radius) / double(grid_n - 1);
    const auto [best, conc] = best_resource_at(candidates, category, x, z);
    if (best == nullptr) {
        out.grid.assign(size_t(grid_n * grid_n), 0.0f);
        return out;
    }
    out.best_resource_id = best->id;
    out.best_resource_name = best->name;
    out.concentration = conc;
    out.peak_x = best->peak_x;
    out.peak_z = best->peak_z;
    double nearest = std::numeric_limits<double>::max();
    for (const ResourcePeak& p : best->peaks) {
        const double d = std::hypot(p.x - x, p.z - z);
        if (d < nearest) {
            nearest = d;
            out.peak_x = p.x;
            out.peak_z = p.z;
        }
    }
    out.grid.reserve(size_t(grid_n * grid_n));
    for (int gz = 0; gz < grid_n; ++gz) {
        const double wz = z - radius + double(gz) * out.step;
        for (int gx = 0; gx < grid_n; ++gx) {
            const double wx = x - radius + double(gx) * out.step;
            out.grid.push_back(float(resource_concentration(*best, wx, wz)));
        }
    }
    return out;
}

std::vector<ResourceClass> parse_resource_classes(const Ini& ini, const std::string& where) {
    std::vector<ResourceClass> out;
    for (const Ini::Section& s : ini.sections()) {
        if (s.name.empty() && s.values.empty()) continue;
        if (!same(s.name, "class")) throw std::runtime_error(where + ": unknown section [" + s.name + "]");
        ResourceClass c;
        c.id = s.get("Id").value_or("");
        if (c.id.empty()) throw std::runtime_error(where + ": [class] missing Id");
        c.name = s.get("Name").value_or(c.id);
        c.kind = s.get("Kind").value_or("");
        c.planet = s.get("Planet").value_or("");
        const std::string cat = s.get("Category").value_or("");
        const auto category = resource_category_from_name(cat);
        if (!category || *category == ResourceCategory::organic || *category == ResourceCategory::salvage) {
            throw std::runtime_error(where + " (" + c.id + "): Category " + cat + " doesn't spawn");
        }
        c.category = *category;
        const std::string gen = s.get("Generator").value_or("false");
        c.generator = gen == "true" || gen == "1" || gen == "yes";
        for (size_t i = 0; i < resource_stat_count; ++i) {
            const std::string_view label = resource_stat_label(ResourceStat(i));
            int lo = 333, hi = 667;
            if (const auto range = s.get(label)) {
                std::istringstream in(*range);
                if (!(in >> lo >> hi)) throw std::runtime_error(where + " (" + c.id + "): " + std::string(label) + " isn't min max");
            }
            lo = std::clamp(lo, 1, 1000);
            c.stats[i] = {lo, std::clamp(hi, lo, 1000)};
        }
        out.push_back(std::move(c));
    }
    return out;
}

std::string resource_spawn_name(uint64_t hash, ResourceCategory category) {
    static constexpr std::array<std::string_view, 30> onsets{
        "b", "c", "d", "f", "g", "h", "j", "k", "l", "m", "n", "p", "r", "s", "t",
        "v", "z", "br", "cr", "dr", "gr", "kr", "pr", "tr", "st", "th", "sh", "ch", "qu", "x"};
    static constexpr std::array<std::string_view, 13> vowels{"a", "e", "i", "o", "u", "a", "e", "o",
                                                             "ai", "ea", "io", "ou", "y"};
    static constexpr std::array<std::string_view, 9> mineral{"ite", "ium", "ine", "ate", "ide", "yte", "ane", "ox", "um"};
    static constexpr std::array<std::string_view, 8> chemical{"ol", "ene", "ide", "ex", "ane", "yl", "ine", "ate"};
    static constexpr std::array<std::string_view, 6> gas{"on", "ium", "ane", "ox", "ene", "is"};
    static constexpr std::array<std::string_view, 7> flora{"ia", "ana", "ella", "is", "ora", "um", "ae"};
    static constexpr std::array<std::string_view, 5> water{"a", "ia", "ine", "ae", "is"};
    static constexpr std::array<std::string_view, 5> energy{"ium", "on", "ex", "ite", "ar"};
    std::span<const std::string_view> ends = mineral;
    switch (category) {
        case ResourceCategory::chemical: ends = chemical; break;
        case ResourceCategory::gas: ends = gas; break;
        case ResourceCategory::flora: ends = flora; break;
        case ResourceCategory::water: ends = water; break;
        case ResourceCategory::energy: ends = energy; break;
        default: break;
    }
    uint64_t h = mix(hash ^ 0x6E616D65ull);
    const auto pick = [&](size_t n) {
        h = mix(h);
        return size_t(h % n);
    };
    std::string name;
    const size_t syllables = 1 + pick(2) + (pick(4) == 0 ? 1 : 0);
    for (size_t i = 0; i < syllables; ++i) {
        name += onsets[pick(onsets.size())];
        name += vowels[pick(vowels.size())];
    }
    // (A consonant between the last vowel and the ending, most of the time.)
    if (pick(3) != 0) name += onsets[pick(17)];
    name += ends[pick(ends.size())];
    name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
    return name;
}

ActiveSpawns resource_spawns(std::span<const ResourceClass> classes, const SpawnRules& rules, uint64_t seed,
                             std::string_view planet, int64_t now) {
    ActiveSpawns out;
    out.next_change = std::numeric_limits<int64_t>::max();
    const uint64_t planet_hash = hash_text(planet);
    const double day = 86400.0;
    for (size_t c = 0; c < resource_category_count; ++c) {
        const ResourceCategory category = ResourceCategory(c);
        const int count = rules.counts[c];
        if (count <= 0) continue;
        std::vector<const ResourceClass*> hand, generators;
        for (const ResourceClass& k : classes) {
            if (k.category != category || (!k.planet.empty() && !same(k.planet, planet))) continue;
            (k.generator ? generators : hand).push_back(&k);
        }
        for (int slot = 0; slot < count; ++slot) {
            // Energy: the first slot a Surveyor's (radioactive), the rest generators'.
            const std::vector<const ResourceClass*>* pool = &hand;
            if (category == ResourceCategory::energy && slot > 0) pool = &generators;
            if (pool->empty()) pool = pool == &hand ? &generators : &hand;
            if (pool->empty()) continue;
            const auto key = [&](uint64_t generation, uint64_t salt) {
                return mix(seed ^ mix(planet_hash ^ mix((uint64_t(c) << 56) ^ (uint64_t(slot) << 48) ^
                                                       (generation << 8) ^ salt)));
            };
            // Its slot's lives, one after another from around the epoch.
            const double span = rules.max_days * day;
            int64_t start = rules.epoch - int64_t(unit(key(0, 1)) * span);
            uint64_t generation = 0;
            int64_t life = 0;
            for (;;) {
                life = int64_t((rules.min_days + unit(key(generation, 2)) * (rules.max_days - rules.min_days)) * day);
                life = std::max<int64_t>(life, 3600);
                if (now < start + life || generation > 1000000) break;
                start += life;
                ++generation;
            }
            const uint64_t h = key(generation, 0);
            const ResourceClass& k = *(*pool)[size_t(key(generation, 3) % pool->size())];
            ResourceDef d;
            d.id = std::format("res_{:012x}", h & 0xFFFFFFFFFFFFull);
            d.name = resource_spawn_name(h, category);
            d.category = category;
            d.profession = category == ResourceCategory::flora ? "foraging" : "surveying";
            for (size_t i = 0; i < resource_stat_count; ++i) {
                const auto [lo, hi] = k.stats[i];
                d.stats[i] = lo + int(std::floor(unit(key(generation, 10 + i)) * double(hi - lo + 1)));
                d.stats[i] = std::clamp(d.stats[i], lo, hi);
            }
            d.seed = uint32_t(h) | 1u;
            d.class_id = k.id;
            d.class_name = k.name;
            d.planet = std::string(planet);
            d.starts = start;
            d.ends = start + life;
            d.generator = k.generator;
            const int peaks = rules.min_peaks + int(key(generation, 4) % uint64_t(std::max(1, rules.max_peaks - rules.min_peaks + 1)));
            for (int p = 0; p < peaks; ++p) {
                ResourcePeak peak;
                peak.x = (unit(key(generation, 100 + p * 3)) * 2.0 - 1.0) * rules.extent;
                peak.z = (unit(key(generation, 101 + p * 3)) * 2.0 - 1.0) * rules.extent;
                peak.radius = rules.min_radius + unit(key(generation, 102 + p * 3)) * (rules.max_radius - rules.min_radius);
                d.peaks.push_back(peak);
            }
            d.peak_x = d.peaks.front().x;
            d.peak_z = d.peaks.front().z;
            d.radius = d.peaks.front().radius;
            out.next_change = std::min(out.next_change, d.ends);
            out.spawns.push_back(std::move(d));
        }
    }
    if (out.spawns.empty()) out.next_change = 0;
    return out;
}

ResourceRegistry& ResourceRegistry::shared() {
    static ResourceRegistry registry;
    return registry;
}

const ResourceDef* ResourceRegistry::find(std::string_view id) const {
    std::lock_guard lock(mutex_);
    const auto it = by_id_.find(std::string(id));
    return it == by_id_.end() ? nullptr : it->second.get();
}

std::pair<const ResourceDef*, bool> ResourceRegistry::add(ResourceDef def) {
    std::lock_guard lock(mutex_);
    auto [it, added] = by_id_.try_emplace(def.id);
    if (added) it->second = std::make_unique<ResourceDef>(std::move(def));
    return {it->second.get(), added};
}

size_t ResourceRegistry::size() const {
    std::lock_guard lock(mutex_);
    return by_id_.size();
}

std::vector<const ResourceDef*> ResourceRegistry::all() const {
    std::lock_guard lock(mutex_);
    std::vector<const ResourceDef*> out;
    out.reserve(by_id_.size());
    for (const auto& [id, def] : by_id_) out.push_back(def.get());
    std::sort(out.begin(), out.end(), [](const ResourceDef* a, const ResourceDef* b) { return a->id < b->id; });
    return out;
}

} // namespace swbfo::core
