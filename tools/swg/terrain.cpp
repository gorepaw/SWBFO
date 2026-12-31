#include "swg/terrain.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <numbers>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <unordered_map>

#include "swg/iff.h"

namespace swbfo::swg {
namespace {

constexpr double pi = 3.14159265358979323846;

double feathered(Feather feather, double t) {
    t = std::clamp(t, 0.0, 1.0);
    switch (feather) {
    case Feather::linear: return t;
    case Feather::ease_in: return t * t;
    case Feather::square_root: return std::sqrt(t);
    case Feather::ease_in_out: return t * t * (3 - 2 * t);
    case Feather::none: return 0;
    }
    return t;
}

Feather to_feather(int32_t value) {
    return value >= 0 && value <= 3 ? Feather(value) : Feather::none;
}

// 1 inside [lo, hi], feathered to 0 at the edges over `fraction` of the range.
double range_amount(double value, double lo, double hi, Feather feather, double fraction) {
    if (!(value > lo && value < hi)) {
        return 0;
    }
    const double width = (hi - lo) * fraction * 0.5;
    if (width <= 0) {
        return 1;
    }
    return feathered(feather, std::min(value - lo, hi - value) / width);
}

double distance_to_segment(double px, double pz, const std::array<double, 2>& a, const std::array<double, 2>& b) {
    const double dx = b[0] - a[0], dz = b[1] - a[1];
    const double length_squared = dx * dx + dz * dz;
    double t = length_squared > 0 ? ((px - a[0]) * dx + (pz - a[1]) * dz) / length_squared : 0;
    t = std::clamp(t, 0.0, 1.0);
    const double cx = a[0] + t * dx - px, cz = a[1] + t * dz - pz;
    return std::sqrt(cx * cx + cz * cz);
}

// --- parsing --------------------------------------------------------------

// The version form inside a node: FORM <type> -> FORM <version>.
const IffNode& version_of(const IffNode& node) {
    for (const IffNode& child : node.children) {
        if (child.form) {
            return child;
        }
    }
    throw std::runtime_error("terrain: '" + node.tag + "' has no version form");
}

// IHDR -> (enabled, name)
std::pair<bool, std::string> read_header(const IffNode& version) {
    const IffNode* ihdr = version.child("IHDR");
    if (!ihdr) {
        return {true, {}};
    }
    IffReader reader(version_of(*ihdr).expect("DATA").data);
    const bool enabled = reader.i32() != 0;
    return {enabled, reader.cstring()};
}

// Parameter bytes: a DATA chunk, or a DATA form's PARM (or inner DATA) chunk.
std::span<const uint8_t> read_parameters(const IffNode& version) {
    for (const IffNode& child : version.children) {
        if (!child.form && child.tag == "DATA") {
            return child.data;
        }
        if (child.form && child.tag == "DATA") {
            if (const IffNode* parm = child.child("PARM")) {
                return parm->data;
            }
            if (const IffNode* data = child.child("DATA")) {
                return data->data;
            }
        }
    }
    return {};
}

std::vector<std::array<double, 2>> read_points(IffReader& reader) {
    const int32_t count = reader.i32();
    std::vector<std::array<double, 2>> points;
    for (int32_t i = 0; i < count; ++i) {
        const double x = reader.f32();
        points.push_back({x, double(reader.f32())});
    }
    return points;
}

bool parse_boundary(const IffNode& node, TerrainBoundary& out) {
    IffReader r(read_parameters(version_of(node)));
    if (node.tag == "BCIR") {
        out.kind = TerrainBoundary::Kind::circle;
        out.center_x = r.f32();
        out.center_z = r.f32();
        out.radius = r.f32();
    } else if (node.tag == "BREC") {
        out.kind = TerrainBoundary::Kind::rectangle;
        const double x0 = r.f32(), z0 = r.f32(), x1 = r.f32(), z1 = r.f32();
        out.min_x = std::min(x0, x1);
        out.max_x = std::max(x0, x1);
        out.min_z = std::min(z0, z1);
        out.max_z = std::max(z0, z1);
    } else if (node.tag == "BPOL") {
        out.kind = TerrainBoundary::Kind::polygon;
        out.points = read_points(r);
    } else if (node.tag == "BPLN") {
        out.kind = TerrainBoundary::Kind::polyline;
        out.points = read_points(r);
    } else {
        return false;
    }
    out.feather = to_feather(r.i32());
    out.feather_amount = r.f32();
    if (out.kind == TerrainBoundary::Kind::circle || out.kind == TerrainBoundary::Kind::rectangle) {
        out.feather_amount = std::clamp(out.feather_amount, 0.0, 1.0);  // a fraction of its size
    }
    if (out.kind == TerrainBoundary::Kind::polyline) {
        out.width = r.f32();
    }
    // A local water table follows: BPOL 0005 has (enabled, height, shader
    // size, shader name), BREC 0003 (enabled, a water type, height, shader
    // size, shader name). Decoded from Naboo's file: its "WATER_TABLEs" layer
    // holds only such boundaries, at 3 m (sea level: Moenia stands at 3.75),
    // its ocean rectangle at -210 m under Kaadara (-192), and Deeja Peak's
    // mountain lakes at 295-385 m, with "wter_*" shaders.
    bool has_water = false;
    if (out.kind == TerrainBoundary::Kind::polygon && r.remaining() >= 8) {
        out.water = r.i32() != 0;
        out.water_height = r.f32();
        has_water = true;
    } else if (out.kind == TerrainBoundary::Kind::rectangle && r.remaining() >= 12) {
        out.water = r.i32() != 0;
        r.i32();  // water type
        out.water_height = r.f32();
        has_water = true;
    }
    if (has_water && r.remaining() >= 5) {
        out.water_shader_size = r.f32();
        out.water_shader = r.cstring();
    }
    return true;
}

bool parse_filter(const IffNode& node, TerrainFilter& out) {
    IffReader r(read_parameters(version_of(node)));
    if (node.tag == "FHGT" || node.tag == "FSLP") {
        out.kind = node.tag == "FHGT" ? TerrainFilter::Kind::height : TerrainFilter::Kind::slope;
        out.min = r.f32();
        out.max = r.f32();
        out.feather = to_feather(r.i32());
        out.feather_amount = r.f32();
    } else if (node.tag == "FFRA") {
        out.kind = TerrainFilter::Kind::fractal;
        out.fractal_id = r.i32();
        out.feather = to_feather(r.i32());
        out.feather_amount = r.f32();
        out.min = r.f32();
        out.max = r.f32();
        out.fractal_scale = r.f32();
    } else if (node.tag == "FDIR") {
        out.kind = TerrainFilter::Kind::direction;
        out.min = r.f32();
        out.max = r.f32();
        out.feather = to_feather(r.i32());
        out.feather_amount = r.f32();
    } else if (node.tag == "FSHD") {
        out.kind = TerrainFilter::Kind::shader;
        out.shader_family = r.i32();
    } else {
        return false;
    }
    return true;
}

// AROA 0005: FORM DATA holds FORM HDTA (SGMT chunks of (x, height, z)
// points, the road's fixed height profile) and a DATA chunk: control points
// (count, then x/z pairs), width, ground texture family, height feather
// (function, amount), and texture feather (function, amount).
void parse_road(const IffNode& node, TerrainRoad& road) {
    const IffNode& version = version_of(node);
    if (const IffNode* data = version.child("DATA"); data && data->form) {
        if (const IffNode* hdta = data->child("HDTA")) {
            for (const IffNode* sgmt : version_of(*hdta).children_with("SGMT")) {
                IffReader r(sgmt->data);
                std::vector<std::array<double, 3>> segment;
                while (r.remaining() >= 12) {
                    const double x = r.f32(), y = r.f32();
                    segment.push_back({x, y, double(r.f32())});
                }
                if (!segment.empty()) {
                    road.segments.push_back(std::move(segment));
                }
            }
        }
    }
    IffReader r(read_parameters(version));
    const std::vector<std::array<double, 2>> control_points = read_points(r);
    road.width = r.f32();
    road.shader_family = r.i32();
    road.height_feather = to_feather(r.i32());
    road.height_feather_amount = r.f32();
    road.shader_feather = to_feather(r.i32());
    road.shader_feather_amount = r.f32();
    if (road.segments.empty() && !control_points.empty()) {
        // No height profile: the road only paints its texture (NaN heights).
        std::vector<std::array<double, 3>> segment;
        for (const auto& p : control_points) {
            segment.push_back({p[0], std::nan(""), p[1]});
        }
        road.segments.push_back(std::move(segment));
    }
}

// The terrain being parsed: flora affectors add their entries to it.
thread_local ProceduralTerrain* parsing_terrain = nullptr;

bool parse_affector(const IffNode& node, TerrainAffector& out) {
    if (node.tag == "AROA") {
        out.kind = TerrainAffector::Kind::road;
        parse_road(node, out.road);
        return true;
    }
    IffReader r(read_parameters(version_of(node)));
    if (node.tag == "AFSC" || node.tag == "AFSN" || node.tag == "AFDN" || node.tag == "AFDF") {
        // Family, operation, remove all, density override (flag, density).
        out.kind = TerrainAffector::Kind::flora;
        out.flora_kind = node.tag == "AFSC"   ? FloraKind::collidable
                         : node.tag == "AFSN" ? FloraKind::non_collidable
                         : node.tag == "AFDN" ? FloraKind::radial
                                              : FloraKind::far_radial;
        const int32_t family = r.i32();
        out.operation = r.i32();
        const bool remove_all = r.i32() != 0;
        const bool override_density = r.i32() != 0;
        const float density = r.f32();
        out.flora_entry = -1;
        if (!remove_all && parsing_terrain != nullptr) {
            FloraEntry entry{out.flora_kind, family, override_density ? density : -1.0f};
            auto& entries = parsing_terrain->flora_entries;
            const auto it = std::find_if(entries.begin(), entries.end(), [&](const FloraEntry& e) {
                return e.kind == entry.kind && e.family == entry.family && e.density == entry.density;
            });
            out.flora_entry = int32_t(it - entries.begin());
            if (it == entries.end()) entries.push_back(entry);
        }
        return true;
    }
    if (node.tag == "ASCN") {
        out.kind = TerrainAffector::Kind::shader_constant;
        out.shader_family = r.i32();
        out.use_feather_clamp = r.i32() != 0;
        out.feather_clamp = r.f32();
    } else if (node.tag == "ASRP") {
        out.kind = TerrainAffector::Kind::shader_replace;
        out.replaced_family = r.i32();
        out.shader_family = r.i32();
        out.use_feather_clamp = r.i32() != 0;
        out.feather_clamp = r.f32();
    } else if (node.tag == "AHCN") {
        out.kind = TerrainAffector::Kind::height_constant;
        out.operation = r.i32();
        out.value = r.f32();
    } else if (node.tag == "AHFR") {
        out.kind = TerrainAffector::Kind::height_fractal;
        out.fractal_id = r.i32();
        out.operation = r.i32();
        out.value = r.f32();
    } else if (node.tag == "AHTR") {
        out.kind = TerrainAffector::Kind::height_terrace;
        out.terrace_fraction = r.f32();
        out.value = r.f32();
    } else {
        return false;
    }
    return true;
}

TerrainLayer parse_layer(const IffNode& layr) {
    const IffNode& version = version_of(layr);
    TerrainLayer layer;
    std::tie(layer.enabled, layer.name) = read_header(version);
    if (const IffNode* adta = version.child("ADTA")) {
        IffReader r(adta->data);
        layer.invert_boundaries = r.i32() != 0;
        layer.invert_filters = r.i32() != 0;
    }
    for (const IffNode& child : version.children) {
        if (!child.form || child.tag == "IHDR") {
            continue;
        }
        if (child.tag == "LAYR") {
            layer.children.push_back(parse_layer(child));
            layer.steps.push_back({.is_layer = true, .layer = layer.children.size() - 1});
            continue;
        }
        if (!read_header(version_of(child)).first) {
            continue;  // disabled
        }
        try {
            TerrainBoundary boundary;
            TerrainFilter filter;
            TerrainAffector affector;
            if (parse_boundary(child, boundary)) {
                if (boundary.water) {
                    layer.water_names.push_back(read_header(version_of(child)).second);
                }
                layer.boundaries.push_back(std::move(boundary));
            } else if (parse_filter(child, filter)) {
                layer.filters.push_back(filter);
            } else if (parse_affector(child, affector)) {
                layer.steps.push_back({.affector = affector});
            }
        } catch (const std::runtime_error&) {
            // A node version with a shorter layout than expected; skip it.
        }
    }
    return layer;
}

Fractal parse_fractal(const IffNode& mfrc) {
    IffReader r(version_of(mfrc).expect("DATA").data);
    Fractal f;
    f.seed = r.i32();
    f.use_bias = r.i32() != 0;
    f.bias = r.f32();
    f.use_gain = r.i32() != 0;
    f.gain = r.f32();
    f.octaves = std::max(0, r.i32());
    f.octave_frequency = r.f32();
    f.octave_amplitude = r.f32();
    f.frequency_x = r.f32();
    f.frequency_z = r.f32();
    f.offset_x = r.f32();
    f.offset_z = r.f32();
    f.combination = r.i32();
    f.initialize();
    return f;
}

// --- evaluation -----------------------------------------------------------

struct Bounds {
    double min_x, min_z, max_x, max_z;
    bool overlaps(const Bounds& o) const {
        return min_x <= o.max_x && max_x >= o.min_x && min_z <= o.max_z && max_z >= o.min_z;
    }
};

Bounds bounds_of(const TerrainBoundary& b) {
    switch (b.kind) {
    case TerrainBoundary::Kind::circle:
        return {b.center_x - b.radius, b.center_z - b.radius, b.center_x + b.radius, b.center_z + b.radius};
    case TerrainBoundary::Kind::rectangle:
        return {b.min_x, b.min_z, b.max_x, b.max_z};
    default: {
        Bounds r{1e30, 1e30, -1e30, -1e30};
        for (const auto& p : b.points) {
            r = {std::min(r.min_x, p[0]), std::min(r.min_z, p[1]), std::max(r.max_x, p[0]), std::max(r.max_z, p[1])};
        }
        const double pad = b.kind == TerrainBoundary::Kind::polyline ? b.width : 0;
        return {r.min_x - pad, r.min_z - pad, r.max_x + pad, r.max_z + pad};
    }
    }
}

// Nearest point on a polyline of (x, height, z) points: (distance, height).
std::pair<double, double> nearest_on_polyline(const std::vector<std::array<double, 3>>& points, double x, double z) {
    if (points.size() == 1) {
        return {std::hypot(x - points[0][0], z - points[0][2]), points[0][1]};
    }
    double best = 1e30, height = 0;
    for (size_t k = 1; k < points.size(); ++k) {
        const auto& a = points[k - 1];
        const auto& b = points[k];
        const double dx = b[0] - a[0], dz = b[2] - a[2];
        const double length_squared = dx * dx + dz * dz;
        const double t = length_squared > 0 ? std::clamp(((x - a[0]) * dx + (z - a[2]) * dz) / length_squared, 0.0, 1.0) : 0;
        const double d = std::hypot(a[0] + t * dx - x, a[2] + t * dz - z);
        if (d < best) {
            best = d;
            height = a[1] + t * (b[1] - a[1]);
        }
    }
    return {best, height};
}

template <typename Fn>
void parallel_rows(int n, bool parallel, Fn&& fn) {
    if (!parallel || n < 512) {
        fn(0, n);
        return;
    }
    const unsigned workers = std::min(unsigned(n), std::max(1u, std::thread::hardware_concurrency()));
    if (workers <= 1) {
        fn(0, n);
        return;
    }
    std::vector<std::thread> threads;
    threads.reserve(workers - 1);
    const int chunk = (n + int(workers) - 1) / int(workers);
    for (unsigned w = 1; w < workers; ++w) {
        const int r0 = int(w) * chunk;
        const int r1 = std::min(n, r0 + chunk);
        if (r0 < r1) {
            threads.emplace_back([&, r0, r1]() { fn(r0, r1); });
        }
    }
    fn(0, std::min(n, chunk));
    for (std::thread& t : threads) {
        t.join();
    }
}

class Evaluator {
public:
    Evaluator(const ProceduralTerrain& terrain, TerrainGrid& grid) : terrain_(terrain), grid_(grid) {
        const double far = grid.origin_x + grid.spacing * (grid.samples - 1);
        const double far_z = grid.origin_z + grid.spacing * (grid.samples - 1);
        region_ = {grid.origin_x, grid.origin_z, far, far_z};
    }

    // Logs every layer and affector that touches sample `index`.
    void trace(size_t index, std::vector<std::string>* out) {
        trace_index_ = index;
        trace_ = out;
    }

    void run() {
        const std::vector<float> everywhere(grid_.heights.size(), 1.0f);
        for (const TerrainLayer& layer : terrain_.layers) {
            process(layer, everywhere);
        }
        if (ramps_) {
            ramp_pads();
        }
    }

    // Records pads and road beds while running, then ramps up to the pads.
    void ramp(PadRamps* ramps) {
        ramps_ = ramps && ramps->degrees > 0 ? ramps : nullptr;
        if (ramps_) {
            pinned_.assign(grid_.heights.size(), 0);
        }
    }

private:
    // What a pad's layer shapes, over the box [c0, c1] x [r0, r1]: its flat
    // top (samples it fully covers) and its feathered edge; and its height.
    struct Pad {
        int c0 = 0, r0 = 0, c1 = 0, r1 = 0;
        double height = 0;
        std::vector<uint8_t> shape;  // row-major over the box: 2 flat top, 1 edge, 0 neither
    };

    void record_pad(double height, const std::vector<float>& amount) {
        if (bounds_.empty() || !bounds_.back()) {
            return;  // unbounded: not a pad
        }
        const Bounds& b = *bounds_.back();
        if (b.max_x - b.min_x > 400 || b.max_z - b.min_z > 400 || !b.overlaps(region_)) {
            return;
        }
        const int n = grid_.samples;
        const int c0 = std::clamp(int(std::floor((b.min_x - grid_.origin_x) / grid_.spacing)), 0, n - 1);
        const int c1 = std::clamp(int(std::ceil((b.max_x - grid_.origin_x) / grid_.spacing)), 0, n - 1);
        const int r0 = std::clamp(int(std::floor((b.min_z - grid_.origin_z) / grid_.spacing)), 0, n - 1);
        const int r1 = std::clamp(int(std::ceil((b.max_z - grid_.origin_z) / grid_.spacing)), 0, n - 1);
        Pad pad{n, n, -1, -1, height, {}};
        bool top = false;
        for (int row = r0; row <= r1; ++row) {
            for (int column = c0; column <= c1; ++column) {
                const float a = amount[grid_.index(column, row)];
                if (a > 0) {
                    pad.c0 = std::min(pad.c0, column), pad.c1 = std::max(pad.c1, column);
                    pad.r0 = std::min(pad.r0, row), pad.r1 = std::max(pad.r1, row);
                    top = top || a >= 0.999f;
                }
            }
        }
        if (!top) {
            return;  // no flat top in the region
        }
        const int w = pad.c1 - pad.c0 + 1;
        pad.shape.assign(size_t(w) * size_t(pad.r1 - pad.r0 + 1), 0);
        for (int row = pad.r0; row <= pad.r1; ++row) {
            for (int column = pad.c0; column <= pad.c1; ++column) {
                const float a = amount[grid_.index(column, row)];
                if (a <= 0) continue;
                pad.shape[size_t(row - pad.r0) * size_t(w) + size_t(column - pad.c0)] = a >= 0.999f ? 2 : 1;
                if (a >= 0.999f) pinned_[grid_.index(column, row)] = 1;
            }
        }
        pads_.push_back(std::move(pad));
    }

    void ramp_pads() {
        const int n = grid_.samples;
        const double spacing = grid_.spacing;
        const double rise = std::tan(ramps_->degrees * pi / 180) * spacing;  // m a sample
        const double rise_diagonal = rise * std::numbers::sqrt2;
        const int reach = int(std::ceil(ramps_->reach / spacing));
        ramps_->pads = pads_.size();
        // Each pad bounds the samples round it: ground under its height no
        // lower than what it shaped (its flat top and edge, as baked) less the
        // slope over the way there, ground over it no higher than that plus
        // it; so nothing it shaped falls away more steeply than the slope, its
        // edge included. A sample is brought into
        // every pad's bounds, whatever their order; where they don't meet
        // (pads of different heights too close for the slope) it goes halfway
        // between. Only land within `none` m of a pad's height is the pad's to
        // ramp (in full within `full` m, less and less beyond: farther off is
        // the land's own relief, not the noise's error), as the land lies
        // round a sample (its height averaged over 5 x 5 samples, leaving out
        // what the pad shaped): a trench a sample wide moves with its banks,
        // and a mesa's rim by a pad cut into it still reads as the mesa.
        const double full = ramps_->full, none = std::max(ramps_->none, full + 1e-6);
        std::vector<float> lo(grid_.heights.size(), -1e30f), hi(grid_.heights.size(), 1e30f);
        std::vector<float> weight(grid_.heights.size(), 0.0f);
        std::vector<double> low, high;
        for (const Pad& pad : pads_) {
            const int c0 = std::max(pad.c0 - reach, 0), c1 = std::min(pad.c1 + reach, n - 1);
            const int r0 = std::max(pad.r0 - reach, 0), r1 = std::min(pad.r1 + reach, n - 1);
            const int w = c1 - c0 + 1, h = r1 - r0 + 1;
            const int pw = pad.c1 - pad.c0 + 1;
            low.assign(size_t(w) * size_t(h), -1e30);
            high.assign(size_t(w) * size_t(h), 1e30);
            const auto cell = [&](int column, int row) { return size_t(row - r0) * size_t(w) + size_t(column - c0); };
            const auto shaped = [&](int column, int row) -> uint8_t {
                if (column < pad.c0 || column > pad.c1 || row < pad.r0 || row > pad.r1) return 0;
                return pad.shape[size_t(row - pad.r0) * size_t(pw) + size_t(column - pad.c0)];
            };
            const auto lie = [&](int column, int row) {
                double sum = 0;
                int count = 0;
                for (int r = std::max(row - 2, 0); r <= std::min(row + 2, n - 1); ++r) {
                    for (int c = std::max(column - 2, 0); c <= std::min(column + 2, n - 1); ++c) {
                        if (shaped(c, r)) continue;
                        sum += grid_.heights[grid_.index(c, r)];
                        ++count;
                    }
                }
                return count ? sum / count : double(grid_.heights[grid_.index(column, row)]);
            };
            for (int row = pad.r0; row <= pad.r1; ++row) {
                for (int column = pad.c0; column <= pad.c1; ++column) {
                    if (shaped(column, row)) {
                        // (Up to the pad's height and down to it: an edge
                        // that climbs a mesa's side raises nothing past it.)
                        const double baked = grid_.heights[grid_.index(column, row)];
                        low[cell(column, row)] = std::min(baked, pad.height);
                        high[cell(column, row)] = std::max(baked, pad.height);
                    }
                }
            }
            // Two chamfer passes (8 neighbors) carry the bounds out.
            const auto pull = [&](int column, int row, int from_column, int from_row, double step) {
                const size_t i = cell(column, row), j = cell(from_column, from_row);
                low[i] = std::max(low[i], low[j] - step);
                high[i] = std::min(high[i], high[j] + step);
            };
            for (int row = r0; row <= r1; ++row) {
                for (int column = c0; column <= c1; ++column) {
                    if (column > c0) pull(column, row, column - 1, row, rise);
                    if (row > r0) {
                        pull(column, row, column, row - 1, rise);
                        if (column > c0) pull(column, row, column - 1, row - 1, rise_diagonal);
                        if (column < c1) pull(column, row, column + 1, row - 1, rise_diagonal);
                    }
                }
            }
            for (int row = r1; row >= r0; --row) {
                for (int column = c1; column >= c0; --column) {
                    if (column < c1) pull(column, row, column + 1, row, rise);
                    if (row < r1) {
                        pull(column, row, column, row + 1, rise);
                        if (column < c1) pull(column, row, column + 1, row + 1, rise_diagonal);
                        if (column > c0) pull(column, row, column - 1, row + 1, rise_diagonal);
                    }
                }
            }
            for (int row = r0; row <= r1; ++row) {
                for (int column = c0; column <= c1; ++column) {
                    const size_t i = grid_.index(column, row);
                    if (pinned_[i] || low[cell(column, row)] <= -1e29) continue;
                    const double off = std::abs(lie(column, row) - pad.height);
                    if (off >= none) continue;
                    // Ground under the pad is only raised, ground over it only lowered.
                    if (grid_.heights[i] < pad.height) {
                        lo[i] = std::max(lo[i], float(low[cell(column, row)]));
                    } else {
                        hi[i] = std::min(hi[i], float(high[cell(column, row)]));
                    }
                    weight[i] = std::max(weight[i], float(std::clamp((none - off) / (none - full), 0.0, 1.0)));
                }
            }
        }
        for (size_t i = 0; i < grid_.heights.size(); ++i) {
            if (weight[i] <= 0) continue;
            float& height = grid_.heights[i];
            const float to = lo[i] <= hi[i] ? std::clamp(height, lo[i], hi[i]) : (lo[i] + hi[i]) * 0.5f;
            const double move = (to - height) * weight[i];
            if (weight[i] < 1 && std::abs(to - height) > 0.01f) {
                ++ramps_->left;
            }
            if (std::abs(move) > 0.01) {
                height = float(height + move);
                ++ramps_->samples;
            }
        }
    }

    double world_x(int column) const { return grid_.origin_x + column * grid_.spacing; }
    double world_z(int row) const { return grid_.origin_z + row * grid_.spacing; }

    const Fractal* fractal(int32_t id) const {
        const auto it = terrain_.fractals.find(id);
        return it == terrain_.fractals.end() ? nullptr : &it->second;
    }

    double slope_degrees(int column, int row) const {
        const int n = grid_.samples;
        const int c0 = std::max(column - 1, 0), c1 = std::min(column + 1, n - 1);
        const int r0 = std::max(row - 1, 0), r1 = std::min(row + 1, n - 1);
        const double dx = (grid_.at(c1, row) - grid_.at(c0, row)) / ((c1 - c0) * grid_.spacing);
        const double dz = (grid_.at(column, r1) - grid_.at(column, r0)) / ((r1 - r0) * grid_.spacing);
        return std::atan(std::sqrt(dx * dx + dz * dz)) * 180.0 / pi;
    }

    // ASSUMPTION: the compass direction the slope faces (downhill), in
    // degrees: 0 toward +Z, 90 toward +X. Only Tatooine uses direction
    // filters, in flora layers. Flat ground has no direction (NaN).
    double direction_degrees(int column, int row) const {
        const int n = grid_.samples;
        const int c0 = std::max(column - 1, 0), c1 = std::min(column + 1, n - 1);
        const int r0 = std::max(row - 1, 0), r1 = std::min(row + 1, n - 1);
        const double dx = (grid_.at(c1, row) - grid_.at(c0, row)) / ((c1 - c0) * grid_.spacing);
        const double dz = (grid_.at(column, r1) - grid_.at(column, r0)) / ((r1 - r0) * grid_.spacing);
        if (dx * dx + dz * dz < 1e-8) {
            return std::nan("");
        }
        return std::atan2(-dx, -dz) * 180.0 / pi;
    }

    // `angle` brought into [lo, lo + 360) before testing the range.
    static double direction_amount(double angle, const TerrainFilter& filter) {
        if (std::isnan(angle)) {
            return 0;
        }
        while (angle < filter.min) {
            angle += 360;
        }
        while (angle >= filter.min + 360) {
            angle -= 360;
        }
        return range_amount(angle, filter.min, filter.max, filter.feather, filter.feather_amount);
    }

    double feather_clamp(const TerrainAffector& affector) const {
        if (affector.use_feather_clamp) {
            return affector.feather_clamp;
        }
        const ShaderFamily* family = terrain_.family(affector.shader_family);
        return family ? family->feather_clamp : 1.0;
    }

    void set_shader(size_t i, int32_t family, double amount, double clamp) {
        if (amount > 0 && amount >= clamp - 1e-6) {
            grid_.shaders[i] = family;
        }
    }

    void process(const TerrainLayer& layer, const std::vector<float>& parent) {
        if (!layer.enabled) {
            return;
        }
        // Skip layers whose boundaries don't touch the region at all.
        if (!layer.boundaries.empty() && !layer.invert_boundaries &&
            std::none_of(layer.boundaries.begin(), layer.boundaries.end(),
                         [&](const TerrainBoundary& b) { return bounds_of(b).overlaps(region_); })) {
            return;
        }

        const int n = grid_.samples;
        std::vector<float> amount(parent);
        auto eval_rows = [&](int r0, int r1) {
            for (int row = r0; row < r1; ++row) {
                for (int column = 0; column < n; ++column) {
                    const size_t i = size_t(row) * size_t(n) + size_t(column);
                    if (amount[i] <= 0) {
                        continue;
                    }
                    const double x = world_x(column), z = world_z(row);
                    // The layer's own amount: its nearest boundary's (1
                    // with none), inverted if it says so; then no more than
                    // any filter passes, inverted if it says so. What its
                    // affectors and sub-layers get is that times its parent's.
                    double own = layer.boundaries.empty() ? 1 : 0;
                    for (const TerrainBoundary& boundary : layer.boundaries) {
                        own = std::max(own, boundary.amount(x, z));
                    }
                    if (layer.invert_boundaries) own = 1 - own;
                    if (own != 0) {
                        for (const TerrainFilter& filter : layer.filters) {
                            own = std::min(own, filter_amount(filter, column, row, x, z));
                            if (own == 0) break;
                        }
                        if (layer.invert_filters) own = 1 - own;
                    }
                    amount[i] = float(amount[i] * own);
                }
            }
        };
        parallel_rows(n, trace_ == nullptr, eval_rows);

        path_.push_back(layer.name);
        if (ramps_) {
            // Where the layer can apply: its boundaries' box within its
            // parent's (none: unbounded, as an inverted layer is).
            std::optional<Bounds> b = bounds_.empty() ? std::nullopt : bounds_.back();
            if (!layer.boundaries.empty() && !layer.invert_boundaries) {
                Bounds own{1e30, 1e30, -1e30, -1e30};
                for (const TerrainBoundary& boundary : layer.boundaries) {
                    const Bounds e = bounds_of(boundary);
                    own = {std::min(own.min_x, e.min_x), std::min(own.min_z, e.min_z), std::max(own.max_x, e.max_x),
                           std::max(own.max_z, e.max_z)};
                }
                b = b ? Bounds{std::max(b->min_x, own.min_x), std::max(b->min_z, own.min_z),
                               std::min(b->max_x, own.max_x), std::min(b->max_z, own.max_z)}
                      : own;
            } else if (layer.invert_boundaries) {
                b = std::nullopt;
            }
            bounds_.push_back(b);
        }
        if (trace_ && amount[trace_index_] > 0) {
            std::string path;
            for (const std::string& name : path_) {
                path += (path.empty() ? "" : " / ") + name;
            }
            trace_->push_back(std::format("layer {}  amount {:.3f}", path, amount[trace_index_]));
        }
        // A layer's affectors act first, in order, then its sub-layers.
        for (int pass = 0; pass < 2; ++pass) {
            for (const TerrainLayer::Step& step : layer.steps) {
                if (pass == 0 && step.is_layer) continue;
                if (pass == 1 && !step.is_layer) continue;
                if (step.is_layer) {
                    process(layer.children[step.layer], amount);
                } else {
                    apply(step.affector, amount);
                    if (trace_ && amount[trace_index_] > 0) {
                        trace_step(step.affector);
                    }
                }
            }
        }
        path_.pop_back();
        if (ramps_) {
            bounds_.pop_back();
        }
    }

    void trace_step(const TerrainAffector& affector) {
        static constexpr const char* kinds[] = {"height constant", "height fractal", "height terrace",
                                                "shader constant", "shader replace", "road", "flora"};
        const size_t i = trace_index_;
        const ShaderFamily* family = terrain_.family(grid_.shaders[i]);
        const bool road = affector.kind == TerrainAffector::Kind::road;
        trace_->push_back(std::format("    {} (op {}, value {:.2f}, family {}) -> height {:.2f}, texture {}",
                                      kinds[size_t(affector.kind)], affector.operation,
                                      road ? affector.road.width : affector.value,
                                      road ? affector.road.shader_family : affector.shader_family, grid_.heights[i],
                                      family ? family->name : "-"));
    }

    double filter_amount(const TerrainFilter& filter, int column, int row, double x, double z) const {
        switch (filter.kind) {
        case TerrainFilter::Kind::height:
            return range_amount(grid_.at(column, row), filter.min, filter.max, filter.feather, filter.feather_amount);
        case TerrainFilter::Kind::slope: {
            // Galaxies tests the ground's normal (its upward part, the
            // cosine of the slope) between the cosines of the two angles,
            // each angle held to 0-90 degrees, and feathers in that measure.
            // (Level ground passes a range from 0 degrees.)
            const auto up = [](double degrees) { return std::cos(std::clamp(degrees, 0.0, 90.0) * pi / 180); };
            const double top = up(filter.min) + (filter.min <= 0 ? 1e-6 : 0.0);
            return range_amount(up(slope_degrees(column, row)), up(filter.max), top, filter.feather,
                                std::clamp(filter.feather_amount, 0.0, 1.0));
        }
        case TerrainFilter::Kind::fractal: {
            const Fractal* f = fractal(filter.fractal_id);
            if (!f) return 1;  // a missing family filters nothing out
            const double value = float(f->sample(x, z) * filter.fractal_scale);
            return range_amount(value, filter.min, filter.max, filter.feather, filter.feather_amount);
        }
        case TerrainFilter::Kind::direction:
            return direction_amount(direction_degrees(column, row), filter);
        case TerrainFilter::Kind::shader:
            return grid_.shaders[grid_.index(column, row)] == filter.shader_family ? 1 : 0;
        case TerrainFilter::Kind::ignored:
            return 1;
        }
        return 1;
    }

    void apply(const TerrainAffector& affector, const std::vector<float>& amount) {
        if (affector.kind == TerrainAffector::Kind::road) {
            apply_road(affector.road, amount);
            return;
        }
        if (affector.kind == TerrainAffector::Kind::flora) {
            const size_t k = size_t(affector.flora_kind);
            if (grid_.flora[k].empty()) return;  // (a trace's grid: no flora kept)
            for (size_t i = 0; i < amount.size(); ++i) {
                if (amount[i] >= 0.5f) grid_.flora[k][i] = int16_t(affector.flora_entry);
            }
            return;
        }
        if (ramps_ && affector.kind == TerrainAffector::Kind::height_constant && affector.operation == 0) {
            record_pad(affector.value, amount);
        }
        const int n = grid_.samples;
        const Fractal* f = affector.kind == TerrainAffector::Kind::height_fractal ? fractal(affector.fractal_id) : nullptr;
        if (affector.kind == TerrainAffector::Kind::height_fractal && !f) {
            return;  // a missing family changes nothing
        }
        const double clamp = feather_clamp(affector);
        auto apply_rows = [&](int r0, int r1) {
            for (int row = r0; row < r1; ++row) {
                for (int column = 0; column < n; ++column) {
                    const size_t i = size_t(row) * size_t(n) + size_t(column);
                    if (amount[i] <= 0) {
                        continue;
                    }
                    if (affector.kind == TerrainAffector::Kind::shader_constant) {
                        set_shader(i, affector.shader_family, amount[i], clamp);
                        continue;
                    }
                    if (affector.kind == TerrainAffector::Kind::shader_replace) {
                        if (grid_.shaders[i] == affector.replaced_family) {
                            set_shader(i, affector.shader_family, amount[i], clamp);
                        }
                        continue;
                    }
                    const double h = grid_.heights[i];
                    double target = h;
                    if (affector.kind == TerrainAffector::Kind::height_terrace) {
                        // Steps `value` m high: flat for the first `terrace_fraction`
                        // of each (from the step's foot), then a ramp to the next
                        // foot. The foot is h less fmod(h, step), as Galaxies takes
                        // it (toward zero, so below 0 the steps turn over).
                        const float step = float(affector.value);
                        if (step > 0) {
                            const float hf = float(h);
                            float rest = std::fmod(hf, step);
                            if (hf == 0) rest += step;
                            const float foot = hf - rest;
                            const float flat_end = step * float(affector.terrace_fraction) + foot;
                            const float top = step + foot;
                            target = hf > flat_end ? (hf - flat_end) / (top - flat_end) * (top - foot) + foot : foot;
                        }
                    } else {
                        const double value = affector.kind == TerrainAffector::Kind::height_fractal
                                                 ? (f ? f->sample(world_x(column), world_z(row)) : 0) * affector.value
                                                 : affector.value;
                        switch (affector.operation) {
                        case 0: target = value; break;
                        case 1: target = h + value; break;
                        case 2: target = h - value; break;
                        case 3: target = h * value; break;
                        default: break;
                        }
                    }
                    grid_.heights[i] = float(h + (target - h) * amount[i]);
                }
            }
        };
        parallel_rows(n, trace_ == nullptr, apply_rows);
    }

    // Within half the road's width of its height profile, blend toward the
    // profile's height and apply its texture, feathered toward the edges.
    void apply_road(const TerrainRoad& road, const std::vector<float>& amount) {
        const double half = road.width * 0.5;
        if (half <= 0 || road.segments.empty()) {
            return;
        }
        Bounds bounds{1e30, 1e30, -1e30, -1e30};
        for (const auto& segment : road.segments) {
            for (const auto& p : segment) {
                bounds = {std::min(bounds.min_x, p[0] - half), std::min(bounds.min_z, p[2] - half),
                          std::max(bounds.max_x, p[0] + half), std::max(bounds.max_z, p[2] + half)};
            }
        }
        if (!bounds.overlaps(region_)) {
            return;
        }
        const int n = grid_.samples;
        const int c0 = std::clamp(int(std::floor((bounds.min_x - grid_.origin_x) / grid_.spacing)), 0, n - 1);
        const int c1 = std::clamp(int(std::ceil((bounds.max_x - grid_.origin_x) / grid_.spacing)), 0, n - 1);
        const int r0 = std::clamp(int(std::floor((bounds.min_z - grid_.origin_z) / grid_.spacing)), 0, n - 1);
        const int r1 = std::clamp(int(std::ceil((bounds.max_z - grid_.origin_z) / grid_.spacing)), 0, n - 1);
        const ShaderFamily* family = terrain_.family(road.shader_family);
        const double clamp = family ? family->feather_clamp : 1.0;
        const auto edge_weight = [&](Feather feather, double fraction, double edge) {
            const double width = half * fraction;
            return width > 0 ? feathered(feather, edge / width) : 1.0;
        };
        for (int row = r0; row <= r1; ++row) {
            for (int column = c0; column <= c1; ++column) {
                const size_t i = grid_.index(column, row);
                if (amount[i] <= 0) {
                    continue;
                }
                double distance = 1e30, height = 0;
                for (const auto& segment : road.segments) {
                    const auto [d, h] = nearest_on_polyline(segment, world_x(column), world_z(row));
                    if (d < distance) {
                        distance = d;
                        height = h;
                    }
                }
                if (distance >= half) {
                    continue;
                }
                const double edge = half - distance;
                if (!std::isnan(height)) {
                    const double w = amount[i] * edge_weight(road.height_feather, road.height_feather_amount, edge);
                    grid_.heights[i] = float(grid_.heights[i] + (height - grid_.heights[i]) * w);
                    if (ramps_ && w >= 0.5) {
                        pinned_[i] = 1;  // a road's bed: no ramp moves it
                    }
                }
                set_shader(i, road.shader_family,
                           amount[i] * edge_weight(road.shader_feather, road.shader_feather_amount, edge), clamp);
            }
        }
    }

    const ProceduralTerrain& terrain_;
    TerrainGrid& grid_;
    std::vector<std::string>* trace_ = nullptr;
    size_t trace_index_ = 0;
    std::vector<std::string> path_;
    Bounds region_{};
    PadRamps* ramps_ = nullptr;
    std::vector<std::optional<Bounds>> bounds_;  // the layers being processed
    std::vector<Pad> pads_;
    std::vector<uint8_t> pinned_;  // flat tops and road beds
};

} // namespace

// Park-Miller "minimal standard" steps (16807 x mod 2^31 - 1), read
// through a shuffle table that the first draw fills after a warm-up.
Fractal::Random::Random(int32_t seed) : state_(-seed) {}

int32_t Fractal::Random::next() {
    constexpr int64_t modulus = 2147483647;
    const auto step = [](int32_t x) { return int32_t(int64_t(x) * 16807 % modulus); };
    if (state_ <= 0 || last_ == 0) {
        state_ = std::max(-state_, 1);
        for (int i = 329; i >= 0; --i) {  // 8 discarded, then the table from its far end
            state_ = step(state_);
            if (i < int(shuffle_.size())) shuffle_[size_t(i)] = state_;
        }
        last_ = shuffle_[0];
    }
    state_ = step(state_);
    const size_t slot = size_t(double(last_) / 6669205.0);  // spreads [0, 2^31) over the 322 slots
    last_ = shuffle_[slot];
    shuffle_[slot] = state_;
    return last_;
}

void Fractal::initialize() {
    Random random(seed);
    constexpr int size = 256;
    const auto draw = [&] { return float(double(random.next() % (2 * size) - size) / size); };
    for (int i = 0; i < size; ++i) {
        permutation_[size_t(i)] = i;
        draw();  // a 1D gradient, unused in 2D but drawn all the same
        float gx = draw(), gz = draw();
        const double length = std::sqrt(double(gx) * gx + double(gz) * gz);
        gradients_[size_t(i)] = {float(gx / length), float(gz / length)};
    }
    for (int i = size - 1; i > 0; --i) {
        const int j = random.next() % size;
        std::swap(permutation_[size_t(i)], permutation_[size_t(j)]);
    }
    for (int i = 0; i < size + 2; ++i) {
        permutation_[size_t(size + i)] = permutation_[size_t(i)];
        gradients_[size_t(size + i)] = gradients_[size_t(i)];
    }
}

double Fractal::noise(double x, double z) const {
    // Lattice cell and offsets; the 4096 shift keeps the usual inputs positive.
    const auto cell = [](double v, int& i0, int& i1, double& r0, double& r1) {
        const double t = v + 4096.0;
        const double whole = std::floor(t);
        i0 = int(int64_t(whole) & 255);
        i1 = (i0 + 1) & 255;
        r0 = t - whole;
        r1 = r0 - 1;
    };
    int x0, x1, z0, z1;
    double rx0, rx1, rz0, rz1;
    cell(x, x0, x1, rx0, rx1);
    cell(z, z0, z1, rz0, rz1);
    const int a = permutation_[size_t(x0)], b = permutation_[size_t(x1)];
    const auto dot = [&](int corner, double rx, double rz) {
        const auto& g = gradients_[size_t(corner)];
        return rx * g[0] + rz * g[1];
    };
    const auto ease = [](double t) { return t * t * (3 - 2 * t); };
    const double sx = ease(rx0), sz = ease(rz0);
    const double low = dot(permutation_[size_t(a + z0)], rx0, rz0);
    const double low_x = dot(permutation_[size_t(b + z0)], rx1, rz0);
    const double high = dot(permutation_[size_t(a + z1)], rx0, rz1);
    const double high_x = dot(permutation_[size_t(b + z1)], rx1, rz1);
    const double near = low + sx * (low_x - low), far = high + sx * (high_x - high);
    return float(near + sz * (far - near));
}

double Fractal::sample(double x, double z) const {
    // Galaxies works in floats here: positions, the scaled coordinates and the sum.
    const float sx = float(x) * frequency_x + offset_x, sz = float(z) * frequency_z + offset_z;
    float weight_sum = 0, w = 1;
    for (int32_t o = 0; o < octaves; ++o) {
        weight_sum += w;
        w *= octave_amplitude;
    }
    const float scale = weight_sum != 0 ? 1.0f / weight_sum : 0.0f;
    float total = 0, frequency = 1, weight = 1;
    for (int32_t o = 0; o < octaves; ++o) {
        const float n = float(noise(double(sx * frequency), double(sz * frequency)));
        switch (combination) {
        case 2: total += (1 - std::fabs(n)) * weight; break;
        case 3: total += std::fabs(n) * weight; break;
        case 4: total += (1 - std::clamp(n, 0.0f, 1.0f)) * weight; break;
        case 5: total += std::clamp(n, 0.0f, 1.0f) * weight; break;
        default: total += n * weight; break;
        }
        frequency *= octave_frequency;
        weight *= octave_amplitude;
    }
    double value = combination == 2 || combination == 3 || combination == 4 || combination == 5
                       ? double(total * scale)
                       : (double(total * scale) + 1.0) * 0.5;
    if (use_bias) {
        value = std::pow(value, std::log(double(bias)) / std::log(0.5));
    }
    if (use_gain) {
        if (value < 0.001) return 0;
        if (value > 0.999) return 1;
        const double power = std::log(1.0 - gain) / std::log(0.5);
        value = value < 0.5 ? std::pow(value * 2, power) * 0.5 : 1.0 - std::pow((1.0 - value) * 2, power) * 0.5;
    }
    return float(value);
}

double TerrainBoundary::amount(double x, double z) const {
    switch (kind) {
    case Kind::circle: {
        // Galaxies feathers a circle over its outer `feather_amount` of the
        // radius, linearly in the squared distance from its center.
        const double d2 = (x - center_x) * (x - center_x) + (z - center_z) * (z - center_z);
        const double r2 = radius * radius;
        if (d2 > r2) {
            return 0;
        }
        const double inner = (1 - feather_amount) * radius;
        const double inner2 = inner * inner;
        return d2 > inner2 && r2 > inner2 ? feathered(feather, 1 - (d2 - inner2) / (r2 - inner2)) : feathered(feather, 1);
    }
    case Kind::rectangle: {
        if (x < min_x || x > max_x || z < min_z || z > max_z) {
            return 0;
        }
        const double edge = std::min({x - min_x, max_x - x, z - min_z, max_z - z});
        const double feather_width = feather_amount * std::min(max_x - min_x, max_z - min_z) * 0.5;
        return feather_width > 0 ? feathered(feather, edge / feather_width) : 1;
    }
    case Kind::polygon: {
        bool inside = false;
        double edge = 1e30;
        for (size_t i = 0, j = points.size() - 1; i < points.size(); j = i++) {
            const auto& a = points[i];
            const auto& b = points[j];
            if ((a[1] > z) != (b[1] > z) && x < (b[0] - a[0]) * (z - a[1]) / (b[1] - a[1]) + a[0]) {
                inside = !inside;
            }
            edge = std::min(edge, distance_to_segment(x, z, a, b));
        }
        if (!inside) {
            return 0;
        }
        return feather_amount > 0 ? feathered(feather, edge / feather_amount) : 1;
    }
    case Kind::polyline: {
        double d = 1e30;
        for (size_t i = 1; i < points.size(); ++i) {
            d = std::min(d, distance_to_segment(x, z, points[i - 1], points[i]));
        }
        if (d >= width) {
            return 0;
        }
        const double feather_width = width * feather_amount;
        return feather_width > 0 ? feathered(feather, (width - d) / feather_width) : 1;
    }
    }
    return 0;
}

namespace {
void collect_water(const TerrainLayer& layer, std::vector<WaterTable>& out) {
    if (!layer.enabled) {
        return;
    }
    size_t named = 0;
    for (const TerrainBoundary& b : layer.boundaries) {
        if (!b.water) {
            continue;
        }
        WaterTable table;
        const std::string& name = named < layer.water_names.size() ? layer.water_names[named] : std::string();
        ++named;
        table.name = name.empty() || name == "BoundaryPolygon" || name == "BoundaryRectangle" ? layer.name : name;
        table.height = b.water_height;
        table.shader = b.water_shader;
        table.shader_size = b.water_shader_size;
        if (b.kind == TerrainBoundary::Kind::rectangle) {
            table.outline = {{b.min_x, b.min_z}, {b.max_x, b.min_z}, {b.max_x, b.max_z}, {b.min_x, b.max_z}};
        } else {
            table.outline = b.points;
        }
        if (table.outline.size() >= 3) {
            out.push_back(std::move(table));
        }
    }
    for (const TerrainLayer& child : layer.children) {
        collect_water(child, out);
    }
}
} // namespace

std::vector<WaterTable> ProceduralTerrain::water_tables() const {
    std::vector<WaterTable> out;
    if (global_water) {
        const double h = map_size / 2;
        out.push_back({"global", global_water_height, {{-h, -h}, {h, -h}, {h, h}, {-h, h}}, global_water_shader,
                       global_water_shader_size});
    }
    for (const TerrainLayer& layer : layers) {
        collect_water(layer, out);
    }
    return out;
}

const FloraFamily* ProceduralTerrain::flora_family(int32_t id) const {
    for (const FloraFamily& f : flora_families) {
        if (f.id == id) return &f;
    }
    return nullptr;
}

const RadialFamily* ProceduralTerrain::radial_family(int32_t id) const {
    for (const RadialFamily& f : radial_families) {
        if (f.id == id) return &f;
    }
    return nullptr;
}

const ShaderFamily* ProceduralTerrain::family(int32_t id) const {
    for (const ShaderFamily& f : shader_families) {
        if (f.id == id) {
            return &f;
        }
    }
    return nullptr;
}

float TerrainGrid::sample_world(double x, double z) const {
    const double gx = std::clamp((x - origin_x) / spacing, 0.0, double(samples - 1));
    const double gz = std::clamp((z - origin_z) / spacing, 0.0, double(samples - 1));
    const int c0 = std::min(int(gx), samples - 2), r0 = std::min(int(gz), samples - 2);
    const double tx = gx - c0, tz = gz - r0;
    const double top = at(c0, r0) + (at(c0 + 1, r0) - at(c0, r0)) * tx;
    const double bottom = at(c0, r0 + 1) + (at(c0 + 1, r0 + 1) - at(c0, r0 + 1)) * tx;
    return float(top + (bottom - top) * tz);
}

std::vector<TerrainLayer> parse_terrain_layer_file(std::span<const uint8_t> bytes) {
    // Its groups (shaders, flora, radial, environment, fractals) and then its
    // layers, each a top-level form of its own. Flora entries aren't kept.
    std::vector<IffNode> roots = parse_iff(bytes);
    std::vector<TerrainLayer> layers;
    for (const IffNode& root : roots) {
        if (root.form && root.tag == "LAYR") {
            layers.push_back(parse_layer(root));
        }
    }
    return layers;
}

ProceduralTerrain parse_procedural_terrain(std::span<const uint8_t> bytes) {
    const IffNode root = parse_iff_root(bytes);
    if (root.tag != "PTAT") {
        throw std::runtime_error("not a procedural terrain file (" + root.tag + ")");
    }
    const IffNode& version = version_of(root);
    const IffNode& generator = version_of(version.expect("TGEN"));

    ProceduralTerrain terrain;
    // Header: the file's name, then map size, chunk width, tiles per chunk,
    // whether there's a global water table and its height, ...
    if (const IffNode* header = version.child("DATA")) {
        IffReader r(header->data);
        r.cstring();
        terrain.map_size = r.f32();
        r.f32();
        r.i32();
        terrain.global_water = r.i32() != 0;
        terrain.global_water_height = r.f32();
        terrain.global_water_shader_size = r.f32();
        terrain.global_water_shader = r.cstring();
        // ... the environment's cycle time, then each flora kind's placement:
        // nearest and furthest drawn, tile size, tile border, seed.
        if (r.remaining() >= 4 + 20 * int(flora_kinds)) {
            r.f32();
            for (FloraPlacement& p : terrain.flora_placement) {
                p.min_distance = r.f32();
                p.max_distance = r.f32();
                p.tile_size = r.f32();
                p.tile_border = r.f32();
                p.seed = r.i32();
            }
        }
    }
    if (const IffNode* flora_group = generator.child("FGRP")) {
        for (const IffNode* ffam : version_of(*flora_group).children_with("FFAM")) {
            IffReader r(ffam->data);
            FloraFamily family;
            family.id = r.i32();
            family.name = r.cstring();
            for (uint8_t& c : family.color) c = r.u8();
            family.density = r.f32();
            family.floats = r.i32() != 0;
            const int32_t count = r.i32();
            for (int32_t i = 0; i < count; ++i) {
                FloraFamily::Child child;
                child.appearance = r.cstring();
                child.weight = r.f32();
                child.sway = r.i32() != 0;
                child.displacement = r.f32();
                child.period = r.f32();
                child.align_to_terrain = r.i32() != 0;
                child.scale = r.i32() != 0;
                child.min_scale = r.f32();
                child.max_scale = r.f32();
                family.children.push_back(std::move(child));
            }
            terrain.flora_families.push_back(std::move(family));
        }
    }
    if (const IffNode* radial_group = generator.child("RGRP")) {
        for (const IffNode* rfam : version_of(*radial_group).children_with("RFAM")) {
            IffReader r(rfam->data);
            RadialFamily family;
            family.id = r.i32();
            family.name = r.cstring();
            for (uint8_t& c : family.color) c = r.u8();
            family.density = r.f32();
            const int32_t count = r.i32();
            for (int32_t i = 0; i < count; ++i) {
                RadialFamily::Child child;
                child.shader = r.cstring();
                child.weight = r.f32();
                child.distance = r.f32();
                child.min_size = r.f32();
                child.max_size = r.f32();
                child.sway = r.i32() != 0;
                child.displacement = r.f32();
                child.period = r.f32();
                child.align_to_terrain = r.i32() != 0;
                child.plus_shape = r.i32() != 0;
                family.children.push_back(std::move(child));
            }
            terrain.radial_families.push_back(std::move(family));
        }
    }
    if (const IffNode* shader_group = generator.child("SGRP")) {
        // SFAM: id, name, surface properties, map color (3 bytes), shader
        // size, feather clamp, then children (count, then name + weight).
        for (const IffNode* sfam : version_of(*shader_group).children_with("SFAM")) {
            IffReader r(sfam->data);
            ShaderFamily family;
            family.id = r.i32();
            family.name = r.cstring();
            family.surface_properties = r.cstring();
            for (uint8_t& c : family.color) {
                c = r.u8();
            }
            family.shader_size = r.f32();
            family.feather_clamp = r.f32();
            const int32_t count = r.i32();
            for (int32_t i = 0; i < count; ++i) {
                ShaderFamily::Child child;
                child.shader = r.cstring();
                child.weight = r.f32();
                family.children.push_back(std::move(child));
            }
            terrain.shader_families.push_back(std::move(family));
        }
    }
    if (const IffNode* fractal_group = generator.child("MGRP")) {
        for (const IffNode* family : version_of(*fractal_group).children_with("MFAM")) {
            IffReader r(family->expect("DATA").data);
            terrain.fractals[r.i32()] = parse_fractal(family->expect("MFRC"));
        }
    }
    parsing_terrain = &terrain;
    try {
        for (const IffNode* layer : generator.expect("LYRS").children_with("LAYR")) {
            terrain.layers.push_back(parse_layer(*layer));
        }
    } catch (...) {
        parsing_terrain = nullptr;
        throw;
    }
    parsing_terrain = nullptr;
    // An entry without its own density takes its family's.
    for (FloraEntry& entry : terrain.flora_entries) {
        if (entry.density >= 0) continue;
        if (entry.kind == FloraKind::collidable || entry.kind == FloraKind::non_collidable) {
            const FloraFamily* f = terrain.flora_family(entry.family);
            entry.density = f ? f->density : 0;
        } else {
            const RadialFamily* f = terrain.radial_family(entry.family);
            entry.density = f ? f->density : 0;
        }
    }
    return terrain;
}

TerrainGrid bake_terrain(const ProceduralTerrain& terrain, double center_x, double center_z, int samples,
                         double spacing, PadRamps* ramps) {
    if (samples < 2) {
        throw std::runtime_error("terrain bake needs at least 2 samples per side");
    }
    TerrainGrid grid;
    grid.samples = samples;
    grid.spacing = spacing;
    grid.origin_x = center_x - spacing * (samples - 1) * 0.5;
    grid.origin_z = center_z - spacing * (samples - 1) * 0.5;
    grid.heights.assign(size_t(samples) * size_t(samples), 0.0f);
    grid.shaders.assign(size_t(samples) * size_t(samples), -1);
    for (size_t k = 0; k < flora_kinds; ++k) {
        grid.flora[k].assign(size_t(samples) * size_t(samples), int16_t(-1));
    }
    Evaluator evaluator(terrain, grid);
    evaluator.ramp(ramps);
    evaluator.run();
    return grid;
}

namespace {

constexpr float unbounded = std::numeric_limits<float>::infinity();

// Carries bounds out over the grid from the samples where `bound` is set
// (finite): with `lower`, ground no lower than a source's height less
// `slope` m a meter on the way there, else no higher than it plus that; no
// farther than `reach` m from it. Two chamfer passes (8 neighbors).
void carry_bounds(int n, double spacing, double slope, double reach, bool lower, std::vector<float>& bound) {
    std::vector<float> way(bound.size(), unbounded);
    for (size_t i = 0; i < bound.size(); ++i) {
        if (std::isfinite(bound[i])) way[i] = 0;
    }
    const double diagonal = spacing * std::numbers::sqrt2;
    const auto pull = [&](size_t i, size_t j, double step) {
        if (!std::isfinite(bound[j]) || way[j] + step > reach) return;
        const float v = float(lower ? bound[j] - slope * step : bound[j] + slope * step);
        if (lower ? !(v <= bound[i]) : !(v >= bound[i])) {
            bound[i] = v;
            way[i] = float(way[j] + step);
        }
    };
    const auto at = [n](int column, int row) { return size_t(row) * size_t(n) + size_t(column); };
    for (int row = 0; row < n; ++row) {
        for (int column = 0; column < n; ++column) {
            const size_t i = at(column, row);
            if (column > 0) pull(i, at(column - 1, row), spacing);
            if (row > 0) {
                pull(i, at(column, row - 1), spacing);
                if (column > 0) pull(i, at(column - 1, row - 1), diagonal);
                if (column < n - 1) pull(i, at(column + 1, row - 1), diagonal);
            }
        }
    }
    for (int row = n - 1; row >= 0; --row) {
        for (int column = n - 1; column >= 0; --column) {
            const size_t i = at(column, row);
            if (column < n - 1) pull(i, at(column + 1, row), spacing);
            if (row < n - 1) {
                pull(i, at(column, row + 1), spacing);
                if (column < n - 1) pull(i, at(column + 1, row + 1), diagonal);
                if (column > 0) pull(i, at(column - 1, row + 1), diagonal);
            }
        }
    }
}

// The point of triangle `t` (x, z) nearest (px, pz), and the triangle's
// height there; nullopt if it stands on edge (no area seen from above).
std::optional<std::array<double, 3>> nearest_on_deck(const std::array<std::array<double, 3>, 3>& t, double px,
                                                     double pz) {
    const double ax = t[0][0], az = t[0][2], bx = t[1][0], bz = t[1][2], cx = t[2][0], cz = t[2][2];
    const double area = (bx - ax) * (cz - az) - (cx - ax) * (bz - az);
    if (std::abs(area) < 1e-6) return std::nullopt;
    const auto weights = [&](double x, double z) {
        const double u = ((bx - x) * (cz - z) - (cx - x) * (bz - z)) / area;
        const double v = ((cx - x) * (az - z) - (ax - x) * (cz - z)) / area;
        return std::array<double, 3>{u, v, 1 - u - v};
    };
    double qx = px, qz = pz;
    std::array<double, 3> w = weights(px, pz);
    if (w[0] < 0 || w[1] < 0 || w[2] < 0) {
        double best = 1e300;
        for (int e = 0; e < 3; ++e) {
            const auto& p = t[e];
            const auto& q = t[(e + 1) % 3];
            const double ex = q[0] - p[0], ez = q[2] - p[2];
            const double len = ex * ex + ez * ez;
            const double k = len > 0 ? std::clamp(((px - p[0]) * ex + (pz - p[2]) * ez) / len, 0.0, 1.0) : 0.0;
            const double x = p[0] + ex * k, z = p[2] + ez * k;
            const double d = (x - px) * (x - px) + (z - pz) * (z - pz);
            if (d < best) best = d, qx = x, qz = z;
        }
        w = weights(qx, qz);
    }
    return std::array<double, 3>{qx, w[0] * t[0][1] + w[1] * t[1][1] + w[2] * t[2][1], qz};
}

} // namespace

void fit_to_objects(TerrainGrid& grid, const std::vector<GroundMark>& marks, ObjectFit& fit) {
    const int n = grid.samples;
    const double s = grid.spacing;
    std::vector<const GroundMark*> ground, spans;
    for (const GroundMark& m : marks) {
        (m.deck.empty() ? ground : spans).push_back(&m);
    }
    fit.marks = ground.size();
    fit.spans = spans.size();

    // Marks by square cells `size` m across.
    using Cells = std::unordered_map<int64_t, std::vector<const GroundMark*>>;
    const auto key = [](int64_t cx, int64_t cz) { return (cx << 32) ^ int64_t(uint32_t(int32_t(cz))); };
    const auto bin = [&](const std::vector<const GroundMark*>& list, double size) {
        Cells cells;
        for (const GroundMark* m : list) {
            cells[key(int64_t(std::floor(m->x / size)), int64_t(std::floor(m->z / size)))].push_back(m);
        }
        return cells;
    };
    const auto each_near = [&](const Cells& cells, double size, double x, double z, double radius, auto&& fn) {
        for (int64_t cx = int64_t(std::floor((x - radius) / size)); cx <= int64_t(std::floor((x + radius) / size)); ++cx) {
            for (int64_t cz = int64_t(std::floor((z - radius) / size)); cz <= int64_t(std::floor((z + radius) / size));
                 ++cz) {
                const auto it = cells.find(key(cx, cz));
                if (it == cells.end()) continue;
                for (const GroundMark* m : it->second) {
                    const double d = std::hypot(m->x - x, m->z - z);
                    if (d <= radius) fn(*m, d);
                }
            }
        }
    };

    // The objects that count: among others, about at their height.
    const Cells by_cluster = bin(ground, fit.cluster);
    std::vector<const GroundMark*> used;
    std::vector<double> heights;
    for (const GroundMark* m : ground) {
        heights.clear();
        each_near(by_cluster, fit.cluster, m->x, m->z, fit.cluster,
                  [&](const GroundMark& other, double) { heights.push_back(other.y); });
        if (heights.size() < fit.least) continue;
        std::nth_element(heights.begin(), heights.begin() + std::ptrdiff_t(heights.size() / 2), heights.end());
        if (std::abs(m->y - heights[heights.size() / 2]) <= fit.agree) used.push_back(m);
    }
    fit.used = used.size();

    // The ground brought to a plane through them (a slope only where they
    // spread wider than `spread` m: a row of walls says nothing of one
    // across it), and the samples moved kept as the ramps' sources.
    constexpr double spread = 8;
    const size_t size = grid.heights.size();
    std::vector<float> lower, upper;
    std::vector<uint8_t> seen(size, 0);
    const Cells by_kernel = bin(used, fit.kernel);
    // How far each stands off the bake: ground the objects round a sample
    // already stand on stays, however a plane through them runs (a terraced
    // town's plaza over the street beside it).
    std::unordered_map<const GroundMark*, double> gaps;
    for (const GroundMark* m : used) {
        gaps[m] = std::abs(m->y - grid.sample_world(m->x, m->z));
    }
    const auto eased = [&](double off) {
        const double t = std::clamp((off - fit.keep) / std::max(fit.full - fit.keep, 1e-6), 0.0, 1.0);
        return t * t * (3 - 2 * t);
    };
    for (const GroundMark* m : used) {
        const int c0 = std::max(0, int(std::ceil((m->x - fit.kernel - grid.origin_x) / s)));
        const int c1 = std::min(n - 1, int(std::floor((m->x + fit.kernel - grid.origin_x) / s)));
        const int r0 = std::max(0, int(std::ceil((m->z - fit.kernel - grid.origin_z) / s)));
        const int r1 = std::min(n - 1, int(std::floor((m->z + fit.kernel - grid.origin_z) / s)));
        for (int row = r0; row <= r1; ++row) {
            for (int column = c0; column <= c1; ++column) {
                const size_t i = grid.index(column, row);
                if (seen[i]) continue;
                seen[i] = 1;
                const double px = grid.origin_x + column * s, pz = grid.origin_z + row * s;
                double w0 = 0, sx = 0, sz = 0, sxx = 0, sxz = 0, szz = 0, sy = 0, sxy = 0, szy = 0, sg = 0;
                each_near(by_kernel, fit.kernel, px, pz, fit.kernel, [&](const GroundMark& o, double d) {
                    const double t = 1 - (d / fit.kernel) * (d / fit.kernel);
                    const double w = t * t, dx = o.x - px, dz = o.z - pz;
                    w0 += w, sx += w * dx, sz += w * dz, sxx += w * dx * dx, sxz += w * dx * dz, szz += w * dz * dz;
                    sy += w * o.y, sxy += w * o.y * dx, szy += w * o.y * dz;
                    sg += w * gaps.at(&o);
                });
                if (w0 <= 1e-9) continue;
                double target = sy / w0;
                const double m11 = sxx + w0 * spread * spread, m22 = szz + w0 * spread * spread;
                const double det = w0 * (m11 * m22 - sxz * sxz) - sx * (sx * m22 - sxz * sz) + sz * (sx * sxz - m11 * sz);
                if (std::abs(det) > 1e-12) {
                    const double a = (sy * (m11 * m22 - sxz * sxz) - sx * (sxy * m22 - sxz * szy) +
                                      sz * (sxy * sxz - m11 * szy)) / det;
                    const double b = (w0 * (sxy * m22 - sxz * szy) - sy * (sx * m22 - sxz * sz) +
                                      sz * (sx * szy - sxy * sz)) / det;
                    const double c = (w0 * (m11 * szy - sxy * sxz) - sx * (sx * szy - sxy * sz) +
                                      sy * (sx * sxz - m11 * sz)) / det;
                    if (std::hypot(b, c) <= 1) target = a;  // steeper: the mean height
                }
                float& h = grid.heights[i];
                const double delta = target - h;
                const double move = delta * eased(std::abs(delta)) * eased(sg / w0) * std::min(1.0, w0);
                if (std::abs(move) < 0.01) continue;
                h = float(h + move);
                if (lower.empty()) lower.assign(size, -unbounded), upper.assign(size, unbounded);
                if (move > 0) {
                    lower[i] = h;
                    ++fit.raised;
                } else {
                    upper[i] = h;
                    ++fit.lowered;
                }
            }
        }
    }
    seen = {};

    // Land beside it ramped; between ground raised and ground lowered too
    // close for the slope, halfway.
    const double slope = std::tan(fit.degrees * pi / 180);
    if (!lower.empty()) {
        carry_bounds(n, s, slope, fit.reach, true, lower);
        carry_bounds(n, s, slope, fit.reach, false, upper);
        for (size_t i = 0; i < size; ++i) {
            const float lo = lower[i], hi = upper[i];
            if (!std::isfinite(lo) && !std::isfinite(hi)) continue;
            float& h = grid.heights[i];
            const float to = lo <= hi ? std::clamp(h, lo, hi) : (lo + hi) * 0.5f;
            if (std::abs(to - h) > 0.01f) {
                h = to;
                ++fit.ramped;
            }
        }
    }
    lower = {};
    upper = {};

    // Cuts under spans' decks, last, so no ramp fills them.
    std::vector<const GroundMark*> chained;
    for (const GroundMark* a : spans) {
        for (const GroundMark* b : spans) {
            if (a != b && std::hypot(a->x - b->x, a->z - b->z) <= fit.chain && std::abs(a->y - b->y) <= 4) {
                chained.push_back(a);
                break;
            }
        }
    }
    fit.spans_used = chained.size();
    if (chained.empty()) return;
    // A sample whose square of the grid meets the deck keeps under it, so
    // the ground between samples does too.
    const double margin = s * std::numbers::sqrt2;
    std::vector<float> ceiling(size, unbounded);
    for (const GroundMark* span : chained) {
        for (const auto& t : span->deck) {
            const double x0 = std::min({t[0][0], t[1][0], t[2][0]}) - margin;
            const double x1 = std::max({t[0][0], t[1][0], t[2][0]}) + margin;
            const double z0 = std::min({t[0][2], t[1][2], t[2][2]}) - margin;
            const double z1 = std::max({t[0][2], t[1][2], t[2][2]}) + margin;
            const int c0 = std::max(0, int(std::ceil((x0 - grid.origin_x) / s)));
            const int c1 = std::min(n - 1, int(std::floor((x1 - grid.origin_x) / s)));
            const int r0 = std::max(0, int(std::ceil((z0 - grid.origin_z) / s)));
            const int r1 = std::min(n - 1, int(std::floor((z1 - grid.origin_z) / s)));
            for (int row = r0; row <= r1; ++row) {
                for (int column = c0; column <= c1; ++column) {
                    const double px = grid.origin_x + column * s, pz = grid.origin_z + row * s;
                    const auto q = nearest_on_deck(t, px, pz);
                    if (!q || std::hypot((*q)[0] - px, (*q)[2] - pz) > margin) continue;
                    float& c = ceiling[grid.index(column, row)];
                    c = std::min(c, float((*q)[1] - fit.clearance));
                }
            }
        }
    }
    // A chain's free ends (no other span's deck within 3 m): ahead of each
    // a cut as wide as the deck, rising from it no steeper than `degrees`,
    // `end_reach` m out, so the way off it climbs to the ground beyond (Deeja
    // Peak's walkway ends 20 m under its plaza's corner), and a floor
    // level with it for `land` m (or to where the ground ahead comes back up
    // to it) and then falling away as steeply, so it lands on ground (its
    // other end, 30 m short of the shuttleport's pad, over a dip in the
    // stand-in noise). Which way is ahead
    // is the chain's: its run over the span and those chained to it (a
    // walkway's cap is wider than it is long).
    const auto joined = [&](const GroundMark* a, const GroundMark* b) {
        return a != b && std::hypot(a->x - b->x, a->z - b->z) <= fit.chain && std::abs(a->y - b->y) <= 4;
    };
    std::vector<float> floor(size, -unbounded);
    for (const GroundMark* span : chained) {
        double mx = 0, mz = 0, count = 0;
        for (const GroundMark* part : chained) {
            if (part != span && !joined(span, part)) continue;
            for (const auto& t : part->deck) {
                for (const auto& v : t) mx += v[0], mz += v[2], ++count;
            }
        }
        if (count == 0) continue;
        mx /= count, mz /= count;
        double cxx = 0, cxz = 0, czz = 0;
        for (const GroundMark* part : chained) {
            if (part != span && !joined(span, part)) continue;
            for (const auto& t : part->deck) {
                for (const auto& v : t) {
                    cxx += (v[0] - mx) * (v[0] - mx), cxz += (v[0] - mx) * (v[2] - mz), czz += (v[2] - mz) * (v[2] - mz);
                }
            }
        }
        const double angle = 0.5 * std::atan2(2 * cxz, cxx - czz);
        const double ax = std::cos(angle), az = std::sin(angle);
        double lo = 1e300, hi = -1e300, wide = 0;
        for (const auto& t : span->deck) {
            for (const auto& v : t) {
                const double a = (v[0] - mx) * ax + (v[2] - mz) * az;
                lo = std::min(lo, a), hi = std::max(hi, a);
                wide = std::max(wide, std::abs(-(v[0] - mx) * az + (v[2] - mz) * ax));
            }
        }
        // (`wide` from the chain's line: a piece off to one side reads wider.)
        for (const int side : {-1, 1}) {
            const double end = side < 0 ? lo : hi;
            const double ex = mx + ax * end, ez = mz + az * end;
            double ey = -1e300;
            for (const auto& t : span->deck) {
                for (const auto& v : t) {
                    if (std::abs((v[0] - mx) * ax + (v[2] - mz) * az - end) <= 1) ey = std::max(ey, v[1]);
                }
            }
            bool continued = false;
            for (const GroundMark* other : chained) {
                if (other == span) continue;
                for (const auto& t : other->deck) {
                    for (const auto& v : t) {
                        continued = continued || (std::hypot(v[0] - ex, v[2] - ez) <= 3 && std::abs(v[1] - ey) <= 4);
                    }
                }
            }
            if (continued) continue;
            ++fit.ends;
            const double ox = ax * side, oz = az * side, half = wide + margin, far = fit.end_reach + half;
            // Level as far as the ground ahead comes back up to the deck, so a
            // dip between it and what it lands on fills (Deeja's pad).
            double level = fit.land;
            for (double along = 0; along <= fit.end_reach; along += s * 0.5) {
                if (grid.sample_world(ex + ox * along, ez + oz * along) >= ey - fit.clearance - 1) level = std::max(level, along);
            }
            const int c0 = std::max(0, int(std::ceil((ex - far - grid.origin_x) / s)));
            const int c1 = std::min(n - 1, int(std::floor((ex + far - grid.origin_x) / s)));
            const int r0 = std::max(0, int(std::ceil((ez - far - grid.origin_z) / s)));
            const int r1 = std::min(n - 1, int(std::floor((ez + far - grid.origin_z) / s)));
            for (int row = r0; row <= r1; ++row) {
                for (int column = c0; column <= c1; ++column) {
                    const double px = grid.origin_x + column * s - ex, pz = grid.origin_z + row * s - ez;
                    const double along = px * ox + pz * oz, across = std::abs(-px * oz + pz * ox);
                    if (along < 0 || along > fit.end_reach || across > half) continue;
                    const size_t i = grid.index(column, row);
                    ceiling[i] = std::min(ceiling[i], float(ey - fit.clearance + slope * along));
                    floor[i] = std::max(floor[i], float(ey - fit.clearance - slope * std::max(0.0, along - level)));
                }
            }
        }
    }
    // Landings first, ramped down beside them, so the cuts keep under decks.
    bool landed = false;
    for (size_t i = 0; i < size; ++i) {
        if (grid.heights[i] < floor[i] - 0.01f) {
            grid.heights[i] = floor[i];
            ++fit.landed;
            landed = true;
        } else {
            floor[i] = -unbounded;  // only what was raised makes ramps
        }
    }
    if (landed) {
        carry_bounds(n, s, slope, fit.reach, true, floor);
        for (size_t i = 0; i < size; ++i) {
            if (grid.heights[i] < floor[i] - 0.01f) {
                grid.heights[i] = floor[i];
                ++fit.ramped;
            }
        }
    }
    floor = {};
    bool any = false;
    for (size_t i = 0; i < size; ++i) {
        if (grid.heights[i] > ceiling[i]) {
            grid.heights[i] = ceiling[i];
            ++fit.cut;
            any = true;
        } else {
            ceiling[i] = unbounded;  // only what was cut makes banks
        }
    }
    if (!any) return;
    carry_bounds(n, s, std::tan(fit.bank_degrees * pi / 180), fit.reach, false, ceiling);
    for (size_t i = 0; i < size; ++i) {
        if (grid.heights[i] > ceiling[i] + 0.01f) {
            grid.heights[i] = ceiling[i];
            ++fit.ramped;
        }
    }
}

double trail_distance(const TerrainTrail& trail, double x, double z) {
    double best = std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < trail.points.size(); ++i) {
        const auto& a = trail.points[i];
        const auto& b = trail.points[std::min(i + 1, trail.points.size() - 1)];
        const double ex = b[0] - a[0], ez = b[1] - a[1], length2 = ex * ex + ez * ez;
        const double t = length2 > 1e-12 ? std::clamp(((x - a[0]) * ex + (z - a[1]) * ez) / length2, 0.0, 1.0) : 0.0;
        best = std::min(best, std::hypot(a[0] + ex * t - x, a[1] + ez * t - z));
    }
    return best;
}

double trail_bed_half(const TerrainTrail& trail, double spacing) {
    return trail.width * 0.5 + spacing * std::numbers::sqrt2;
}

void lay_trails(TerrainGrid& grid, const std::vector<TerrainTrail>& trails, TrailLay& lay) {
    const int n = int(grid.samples);
    const double s = grid.spacing;
    const size_t size = grid.heights.size();
    const double rise = std::tan(lay.degrees * pi / 180);
    std::vector<float> bed(size, unbounded);
    // Which trail laid each bed sample (the last over it), for its banks.
    std::vector<int16_t> laid_by(size, -1);
    for (size_t which = 0; which < trails.size(); ++which) {
        const TerrainTrail& trail = trails[which];
        if (trail.points.size() < 2) continue;
        // Its line every half sample, the ground's height along it (or the
        // points' own, and between two points given heights a straight run
        // from one to the other: a causeway), then no steeper than
        // `degrees`: each way in turn, the heights given held.
        struct Stop {
            double x, z, at, h;
            bool held;
        };
        std::vector<Stop> line;
        double at = 0;
        for (size_t k = 0; k + 1 < trail.points.size(); ++k) {
            const auto& a = trail.points[k];
            const auto& b = trail.points[k + 1];
            const double length = std::hypot(b[0] - a[0], b[1] - a[1]);
            const int steps = std::max(1, int(std::ceil(length / (s * 0.5))));
            const bool run = !std::isnan(a[2]) && !std::isnan(b[2]);
            for (int i = (k == 0 ? 0 : 1); i <= steps; ++i) {
                const double t = double(i) / steps;
                const double x = a[0] + (b[0] - a[0]) * t, z = a[1] + (b[1] - a[1]) * t;
                const bool end = (i == 0 && !std::isnan(a[2])) || (i == steps && !std::isnan(b[2]));
                const double h = run ? a[2] + (b[2] - a[2]) * t : end ? (i == 0 ? a[2] : b[2]) : grid.sample_world(x, z);
                line.push_back({x, z, at + length * t, h, run || end});
            }
            at += length;
        }
        for (int pass = 0; pass < 3; ++pass) {
            for (size_t i = 1; i < line.size(); ++i) {
                Stop& p = line[i];
                const double d = (p.at - line[i - 1].at) * rise;
                if (!p.held) p.h = std::clamp(p.h, line[i - 1].h - d, line[i - 1].h + d);
            }
            for (size_t i = line.size() - 1; i-- > 0;) {
                Stop& p = line[i];
                const double d = (line[i + 1].at - p.at) * rise;
                if (!p.held) p.h = std::clamp(p.h, line[i + 1].h - d, line[i + 1].h + d);
            }
        }
        // Its bed: each sample within half its width (and a sample's
        // diagonal, so the ground between samples is level too) at the
        // height of the nearest stop.
        const double half = trail_bed_half(trail, s);
        double x0 = 1e300, x1 = -1e300, z0 = 1e300, z1 = -1e300;
        for (const Stop& p : line) x0 = std::min(x0, p.x), x1 = std::max(x1, p.x), z0 = std::min(z0, p.z), z1 = std::max(z1, p.z);
        const int c0 = std::max(0, int(std::ceil((x0 - half - grid.origin_x) / s)));
        const int c1 = std::min(n - 1, int(std::floor((x1 + half - grid.origin_x) / s)));
        const int r0 = std::max(0, int(std::ceil((z0 - half - grid.origin_z) / s)));
        const int r1 = std::min(n - 1, int(std::floor((z1 + half - grid.origin_z) / s)));
        for (int row = r0; row <= r1; ++row) {
            for (int column = c0; column <= c1; ++column) {
                const double px = grid.origin_x + column * s, pz = grid.origin_z + row * s;
                const Stop* nearest = nullptr;
                double best = half;
                for (const Stop& p : line) {
                    const double d = std::hypot(p.x - px, p.z - pz);
                    if (d <= best) best = d, nearest = &p;
                }
                // (Cut = no: only where it's over the ground there; where
                // the ground's higher, nothing's laid, nor banked from it.)
                if (nearest && (trail.cut || nearest->h > grid.heights[grid.index(column, row)])) {
                    bed[grid.index(column, row)] = float(nearest->h);
                    laid_by[grid.index(column, row)] = int16_t(which);
                }
            }
        }
    }
    bool any = false;
    for (size_t i = 0; i < size; ++i) {
        if (!std::isfinite(bed[i])) continue;
        grid.heights[i] = bed[i];
        ++lay.laid;
        any = true;
    }
    if (!any) return;
    // Banks: beside it no steeper than `bank_degrees` up or down (only up
    // from it if it doesn't cut), out to `reach` (each trail's own, else the
    // lay's; trails banking alike together); where both can't hold, halfway.
    const auto bank_of = [&](const TerrainTrail& t) {
        return std::tuple{std::isnan(t.bank_degrees) ? lay.bank_degrees : t.bank_degrees,
                          std::isnan(t.reach) ? lay.reach : t.reach, t.cut};
    };
    std::vector<float> lower(size, -unbounded), upper(size, unbounded);
    std::vector<std::tuple<double, double, bool>> done;
    for (const TerrainTrail& trail : trails) {
        const auto banking = bank_of(trail);
        if (std::find(done.begin(), done.end(), banking) != done.end()) continue;
        done.push_back(banking);
        std::vector<float> low(size, -unbounded), high(size, unbounded);
        bool some = false;
        for (size_t i = 0; i < size; ++i) {
            if (laid_by[i] < 0 || bank_of(trails[size_t(laid_by[i])]) != banking) continue;
            low[i] = high[i] = bed[i];
            some = true;
        }
        if (!some) continue;
        const auto [degrees, reach, cuts] = banking;
        const double bank = std::tan(degrees * pi / 180);
        carry_bounds(n, s, bank, reach, true, low);
        if (cuts) {
            carry_bounds(n, s, bank, reach, false, high);
        } else {
            std::fill(high.begin(), high.end(), unbounded);
        }
        for (size_t i = 0; i < size; ++i) {
            lower[i] = std::max(lower[i], low[i]);
            upper[i] = std::min(upper[i], high[i]);
        }
    }
    for (size_t i = 0; i < size; ++i) {
        if (std::isfinite(bed[i])) continue;
        const float lo = lower[i], hi = upper[i];
        if (!std::isfinite(lo) && !std::isfinite(hi)) continue;
        float& h = grid.heights[i];
        const float to = lo <= hi ? std::clamp(h, lo, hi) : (lo + hi) * 0.5f;
        if (std::abs(to - h) > 0.01f) {
            h = to;
            ++lay.banked;
        }
    }
}

std::array<double, 2> GroundPad::local(double wx, double wz) const {
    const double dx = wx - x, dz = wz - z;
    return {dx * x_axis_x + dz * x_axis_z, dx * z_axis_x + dz * z_axis_z};
}

double GroundPad::reach() const {
    double r = 0;
    for (const Area& a : areas) {
        const TerrainBoundary& b = a.boundary;
        switch (b.kind) {
        case TerrainBoundary::Kind::circle: r = std::max(r, std::hypot(b.center_x, b.center_z) + b.radius); break;
        case TerrainBoundary::Kind::rectangle:
            r = std::max(r, std::hypot(std::max(std::abs(b.min_x), std::abs(b.max_x)),
                                       std::max(std::abs(b.min_z), std::abs(b.max_z))));
            break;
        default:
            for (const auto& p : b.points) r = std::max(r, std::hypot(p[0], p[1]) + b.width);
        }
    }
    return r;
}

namespace {
void collect_pad_areas(const TerrainLayer& layer, std::vector<GroundPad::Area>& out) {
    if (!layer.enabled) return;
    for (const TerrainLayer::Step& step : layer.steps) {
        if (step.is_layer) {
            collect_pad_areas(layer.children[step.layer], out);
            continue;
        }
        const TerrainAffector& a = step.affector;
        if (a.kind != TerrainAffector::Kind::height_constant || a.operation != 0) continue;
        for (const TerrainBoundary& b : layer.boundaries) {
            if (b.kind != TerrainBoundary::Kind::circle && b.kind != TerrainBoundary::Kind::rectangle) continue;
            out.push_back({b, a.value});
        }
    }
}
} // namespace

std::vector<GroundPad::Area> pad_areas(const std::vector<TerrainLayer>& layers) {
    std::vector<GroundPad::Area> out;
    for (const TerrainLayer& layer : layers) collect_pad_areas(layer, out);
    return out;
}

void flatten_pads(TerrainGrid& grid, const std::vector<GroundPad>& pads, PadFlatten& out) {
    const int n = grid.samples;
    const double s = grid.spacing;
    for (const GroundPad& pad : pads) {
        if (pad.areas.empty()) continue;
        const double r = pad.reach();
        const int c0 = std::max(0, int(std::floor((pad.x - r - grid.origin_x) / s)));
        const int c1 = std::min(n - 1, int(std::ceil((pad.x + r - grid.origin_x) / s)));
        const int r0 = std::max(0, int(std::floor((pad.z - r - grid.origin_z) / s)));
        const int r1 = std::min(n - 1, int(std::ceil((pad.z + r - grid.origin_z) / s)));
        if (c0 > c1 || r0 > r1) continue;
        ++out.pads;
        for (int row = r0; row <= r1; ++row) {
            for (int column = c0; column <= c1; ++column) {
                const auto [lx, lz] = pad.local(grid.origin_x + column * s, grid.origin_z + row * s);
                float& h = grid.heights[grid.index(column, row)];
                const float before = h;
                for (const GroundPad::Area& a : pad.areas) {
                    // Each sample takes the amount from 1.5 samples nearer
                    // the area's middle: its level ground reaches a sample
                    // past where it's fully level, so the bake's 4 m cells
                    // over all of that are flat (read where they were, a
                    // cell across the edge still sloped by up to a third of
                    // the ground's rise: 1.3 m under Janus's warehouse).
                    const TerrainBoundary& b = a.boundary;
                    const bool circle = b.kind == TerrainBoundary::Kind::circle;
                    const double mx = circle ? b.center_x : (b.min_x + b.max_x) * 0.5;
                    const double mz = circle ? b.center_z : (b.min_z + b.max_z) * 0.5;
                    const double off = std::hypot(lx - mx, lz - mz), in = std::min(off, s * 1.5);
                    const double t = off > 0 ? (off - in) / off : 0;
                    const double amount = b.amount(mx + (lx - mx) * t, mz + (lz - mz) * t);
                    if (amount > 0) h = float(h + (pad.height + a.height - h) * amount);
                }
                if (std::abs(h - before) > 0.001f) ++out.samples;
            }
        }
    }
}

std::vector<std::string> trace_terrain(const ProceduralTerrain& terrain, double x, double z) {
    // A 3 x 3 grid at 1 m spacing, so slope and direction filters see neighbors.
    TerrainGrid grid;
    grid.samples = 3;
    grid.spacing = 1;
    grid.origin_x = x - 1;
    grid.origin_z = z - 1;
    grid.heights.assign(9, 0.0f);
    grid.shaders.assign(9, -1);
    for (size_t k = 0; k < flora_kinds; ++k) {
        grid.flora[k].assign(9, int16_t(-1));
    }
    std::vector<std::string> out;
    Evaluator evaluator(terrain, grid);
    evaluator.trace(4, &out);
    evaluator.run();
    return out;
}

std::vector<uint8_t> samples_near_holes(const std::vector<swbfo::core::TerrainHoles>& patches, int samples,
                                        double spacing, double origin_x, double origin_z, double reach) {
    std::vector<uint8_t> out(size_t(std::max(samples, 0)) * size_t(std::max(samples, 0)), 0);
    if (samples <= 0 || spacing <= 0) return out;
    const double r2 = reach * reach;
    for (const swbfo::core::TerrainHoles& p : patches) {
        for (int row = 0; row < p.height; ++row) {
            const uint8_t* line = p.cells.data() + size_t(row) * size_t(p.width);
            const double z = p.z0 + (row + 0.5) * p.cell;
            for (int column = 0; column < p.width; ++column) {
                if (line[column] == 0) continue;
                const double x = -(p.x0 + (column + 0.5) * p.cell);  // (Galaxies x)
                const int c0 = std::max(0, int(std::ceil((x - reach - origin_x) / spacing)));
                const int c1 = std::min(samples - 1, int(std::floor((x + reach - origin_x) / spacing)));
                const int r0 = std::max(0, int(std::ceil((z - reach - origin_z) / spacing)));
                const int r1 = std::min(samples - 1, int(std::floor((z + reach - origin_z) / spacing)));
                for (int r = r0; r <= r1; ++r) {
                    const double dz = origin_z + r * spacing - z;
                    for (int c = c0; c <= c1; ++c) {
                        const double dx = origin_x + c * spacing - x;
                        if (dx * dx + dz * dz <= r2) out[size_t(r) * size_t(samples) + size_t(c)] = 1;
                    }
                }
            }
        }
    }
    return out;
}
} // namespace swbfo::swg
