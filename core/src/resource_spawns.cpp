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
    // The nearest rich place of any of the kind's resources, not only the
    // best one here: which is best away from every peak is the wave noise's
    // pick, it flips every few steps, and its nearest peak can be kilometres
    // past another's (following it went in circles).
    double nearest = std::numeric_limits<double>::max();
    const auto consider = [&](double px, double pz) {
        const double d = std::hypot(px - x, pz - z);
        if (d < nearest) {
            nearest = d;
            out.peak_x = px;
            out.peak_z = pz;
        }
    };
    for (const ResourceDef* r : candidates) {
        if (r == nullptr || r->category != category) continue;
        if (r->peaks.empty()) consider(r->peak_x, r->peak_z);
        for (const ResourcePeak& p : r->peaks) consider(p.x, p.z);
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
        if (same(s.name, "type")) continue;  // (parse_resource_types')
        if (!same(s.name, "class")) throw std::runtime_error(where + ": unknown section [" + s.name + "]");
        ResourceClass c;
        c.id = s.get("Id").value_or("");
        if (c.id.empty()) throw std::runtime_error(where + ": [class] missing Id");
        c.name = s.get("Name").value_or(c.id);
        c.kind = s.get("Kind").value_or("");
        c.planet = s.get("Planet").value_or("");
        const std::string cat = s.get("Category").value_or("");
        const auto category = resource_category_from_name(cat);
        // (Organic: a creature's, given by bodies, never spawning.)
        if (!category || *category == ResourceCategory::component) {
            throw std::runtime_error(where + " (" + c.id + "): Category " + cat + " isn't a resource class's");
        }
        c.category = *category;
        std::istringstream types(s.get("Types").value_or(""));
        for (std::string t; types >> t;) c.types.push_back(std::move(t));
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
            hi = std::clamp(hi, lo, 1000);
            // (Its one roll in the range, from its Id: the same every time, everywhere.)
            const uint64_t roll = mix(hash_text(c.id) ^ (0x5354ull << 8) ^ uint64_t(i));
            c.stats[i] = std::clamp(lo + int(std::floor(unit(roll) * double(hi - lo + 1))), lo, hi);
        }
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<ResourceType> parse_resource_types(const Ini& ini, const std::string& where) {
    std::vector<ResourceType> out;
    for (const Ini::Section& s : ini.sections()) {
        if (!same(s.name, "type")) continue;
        ResourceType t;
        t.id = s.get("Id").value_or("");
        if (t.id.empty()) throw std::runtime_error(where + ": [type] missing Id");
        t.name = s.get("Name").value_or(t.id);
        t.parent = s.get("Parent").value_or("");
        out.push_back(std::move(t));
    }
    return out;
}

std::vector<int64_t> split_harvest(int64_t total, const std::vector<int>& weights) {
    std::vector<int64_t> share(weights.size(), 0);
    if (weights.empty() || total <= 0) return share;
    int64_t sum = 0;
    for (const int w : weights) sum += std::max(1, w);
    std::vector<std::pair<int64_t, size_t>> rest;  // (remainder in sum's parts, index)
    int64_t given = 0;
    for (size_t i = 0; i < weights.size(); ++i) {
        const int64_t exact = total * int64_t(std::max(1, weights[i]));
        share[i] = exact / sum;
        given += share[i];
        rest.emplace_back(exact % sum, i);
    }
    // (Biggest remainder first; a tie to the first listed, meat before hide before bone.)
    std::stable_sort(rest.begin(), rest.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t k = 0; given < total; ++k, ++given) ++share[rest[k % rest.size()].second];
    if (total >= int64_t(weights.size())) {
        for (int64_t& s : share) {
            if (s > 0) continue;
            *std::max_element(share.begin(), share.end()) -= 1;
            s = 1;
        }
    }
    return share;
}

ResourceDef resource_material(const ResourceClass& k) {
    ResourceDef d;
    d.id = k.id;
    d.name = k.name;
    d.category = k.category;
    d.profession = k.category == ResourceCategory::flora || k.category == ResourceCategory::organic ? "foraging"
                                                                                                     : "surveying";
    d.stats = k.stats;
    d.seed = uint32_t(hash_text(k.id)) | 1u;
    d.class_id = k.id;
    d.class_name = k.name;
    d.generator = k.generator;
    return d;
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
        // The types every planet keeps (rules.ensure): each its own pool of
        // this category's classes of it (a class in the first that names it),
        // the rest the others'.
        std::vector<std::vector<const ResourceClass*>> ensured;
        ensured.reserve(rules.ensure.size());
        if (category != ResourceCategory::energy) {
            std::vector<const ResourceClass*> rest;
            std::vector<std::vector<const ResourceClass*>> by_type(rules.ensure.size());
            for (const ResourceClass* k : hand) {
                size_t t = 0;
                for (; t < rules.ensure.size(); ++t) {
                    const std::string& want = rules.ensure[t];
                    if (k->id == want || std::find(k->types.begin(), k->types.end(), want) != k->types.end()) break;
                }
                (t < rules.ensure.size() ? by_type[t] : rest).push_back(k);
            }
            for (auto& v : by_type) {
                if (!v.empty()) ensured.push_back(std::move(v));
            }
            if (!ensured.empty()) hand = std::move(rest);
        }
        // Each slot's pool: the ensured types' first, then the rest's, a slot
        // for each class left; slots past those share the ensured pools (a
        // planet's gases are all reactive or inert). Energy: the first slot a
        // Surveyor's (radioactive), the rest generators'.
        std::vector<const std::vector<const ResourceClass*>*> pools(size_t(count), nullptr);
        for (int slot = 0; slot < count; ++slot) {
            if (size_t(slot) < ensured.size()) {
                pools[size_t(slot)] = &ensured[size_t(slot)];
                continue;
            }
            if (!ensured.empty() && size_t(slot) >= ensured.size() + hand.size()) {
                pools[size_t(slot)] = &ensured[(size_t(slot) - ensured.size() - hand.size()) % ensured.size()];
                continue;
            }
            const std::vector<const ResourceClass*>* pool = &hand;
            if (category == ResourceCategory::energy && slot > 0) pool = &generators;
            if (pool->empty()) pool = pool == &hand ? &generators : &hand;
            if (!pool->empty()) pools[size_t(slot)] = pool;
        }
        for (int slot = 0; slot < count; ++slot) {
            if (pools[size_t(slot)] == nullptr) continue;
            // The slots sharing a pool split it (every n-th class, from its place
            // among them): a planet never has two spawns of one class at once.
            // (Fewer classes than slots: the slots past them stay empty.)
            size_t sharers = 0, place = 0;
            for (int other = 0; other < count; ++other) {
                if (pools[size_t(other)] != pools[size_t(slot)]) continue;
                if (other == slot) place = sharers;
                ++sharers;
            }
            std::vector<const ResourceClass*> share;
            for (size_t i = place; i < pools[size_t(slot)]->size(); i += sharers) share.push_back((*pools[size_t(slot)])[i]);
            if (share.empty()) continue;
            const std::vector<const ResourceClass*>* pool = &share;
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
            d.name = k.name;  // (its class's: "Culsion Inert Gas")
            d.category = category;
            d.profession = category == ResourceCategory::flora ? "foraging" : "surveying";
            d.stats = k.stats;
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

std::string resource_spawn_rekeyed(std::string_view id, std::string_view class_id) {
    const uint64_t h = mix(hash_text(id) ^ mix(hash_text(class_id) ^ 0x52454B4559ull));
    return std::format("res_{:012x}", h & 0xFFFFFFFFFFFFull);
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
