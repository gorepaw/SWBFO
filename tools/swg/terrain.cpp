#include "swg/terrain.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <numeric>
#include <optional>
#include <random>
#include <stdexcept>
#include <thread>

#include "swg/iff.h"

namespace swbfo::swg {
namespace {

constexpr double pi = 3.14159265358979323846;

double feathered(Feather feather, double t) {
    t = std::clamp(t, 0.0, 1.0);
    switch (feather) {
    case Feather::linear: return t;
    case Feather::ease_in: return t * t;
    case Feather::ease_out: return 1 - (1 - t) * (1 - t);
    case Feather::ease_in_out: return t * t * (3 - 2 * t);
    }
    return t;
}

Feather to_feather(int32_t value) {
    return value >= 0 && value <= 3 ? Feather(value) : Feather::linear;
}

// 1 inside [lo, hi], feathered to 0 at the edges over `fraction` of the range.
double range_amount(double value, double lo, double hi, Feather feather, double fraction) {
    if (value < lo || value > hi) {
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

double bias_function(double b, double t) {
    return t <= 0 ? 0 : std::pow(t, std::log(std::max(b, 1e-6)) / std::log(0.5));
}

double gain_function(double g, double t) {
    return t < 0.5 ? bias_function(1 - g, 2 * t) / 2 : 1 - bias_function(1 - g, 2 - 2 * t) / 2;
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
    f.octaves = std::max(1, r.i32());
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
                    if (!layer.boundaries.empty()) {
                        double b = 0;
                        for (const TerrainBoundary& boundary : layer.boundaries) {
                            b = std::max(b, boundary.amount(x, z));
                        }
                        amount[i] *= float(layer.invert_boundaries ? 1 - b : b);
                    }
                    if (!layer.filters.empty() && amount[i] > 0) {
                        double f = 1;
                        for (const TerrainFilter& filter : layer.filters) {
                            f = std::min(f, filter_amount(filter, column, row, x, z));
                        }
                        amount[i] *= float(layer.invert_filters ? 1 - f : f);
                    }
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
        for (const TerrainLayer::Step& step : layer.steps) {
            if (step.is_layer) {
                process(layer.children[step.layer], amount);
            } else {
                apply(step.affector, amount);
                if (trace_ && amount[trace_index_] > 0) {
                    trace_step(step.affector);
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
        case TerrainFilter::Kind::slope:
            return range_amount(slope_degrees(column, row), filter.min, filter.max, filter.feather,
                                filter.feather_amount);
        case TerrainFilter::Kind::fractal: {
            const Fractal* f = fractal(filter.fractal_id);
            const double value = f ? f->sample(x, z) * filter.fractal_scale : 0;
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
                        const double step = affector.value;
                        if (step > 0) {
                            const double base = std::floor(h / step) * step;
                            const double t = (h - base) / step;
                            const double edge = std::max(affector.terrace_fraction, 1e-6);
                            target = base + step * std::clamp((t - (1 - edge)) / edge, 0.0, 1.0);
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

void Fractal::initialize() {
    std::array<uint8_t, 256> values;
    std::iota(values.begin(), values.end(), uint8_t(0));
    std::mt19937 rng(static_cast<uint32_t>(seed));
    std::shuffle(values.begin(), values.end(), rng);
    for (size_t i = 0; i < 512; ++i) {
        permutation_[i] = values[i & 255];
    }
}

double Fractal::noise(double x, double z) const {
    const double fx = std::floor(x), fz = std::floor(z);
    const int xi = int(int64_t(fx) & 255), zi = int(int64_t(fz) & 255);
    const double dx = x - fx, dz = z - fz;
    auto fade = [](double t) { return t * t * t * (t * (t * 6 - 15) + 10); };
    auto grad = [](int hash, double gx, double gz) {
        switch (hash & 7) {
        case 0: return gx + gz;
        case 1: return gx - gz;
        case 2: return -gx + gz;
        case 3: return -gx - gz;
        case 4: return gx;
        case 5: return -gx;
        case 6: return gz;
        default: return -gz;
        }
    };
    const int aa = permutation_[size_t(permutation_[size_t(xi)] + zi)];
    const int ab = permutation_[size_t(permutation_[size_t(xi)] + zi + 1)];
    const int ba = permutation_[size_t(permutation_[size_t(xi + 1)] + zi)];
    const int bb = permutation_[size_t(permutation_[size_t(xi + 1)] + zi + 1)];
    const double u = fade(dx), v = fade(dz);
    const double x0 = grad(aa, dx, dz) + u * (grad(ba, dx - 1, dz) - grad(aa, dx, dz));
    const double x1 = grad(ab, dx, dz - 1) + u * (grad(bb, dx - 1, dz - 1) - grad(ab, dx, dz - 1));
    return x0 + v * (x1 - x0);
}

double Fractal::sample(double x, double z) const {
    const double sx = x * frequency_x + offset_x, sz = z * frequency_z + offset_z;
    double total = combination == 1 ? 1.0 : 0.0;
    double amplitude = 1, frequency = 1, max_amplitude = 0;
    for (int32_t o = 0; o < octaves; ++o) {
        const double n = std::clamp(noise(sx * frequency, sz * frequency), -1.0, 1.0);
        switch (combination) {
        case 1: total *= 1 + amplitude * n; break;
        case 2:
        case 4: total += amplitude * (1 - 2 * std::abs(n)); break;
        case 3:
        case 5: total += amplitude * (2 * std::abs(n) - 1); break;
        default: total += amplitude * n; break;
        }
        max_amplitude += amplitude;
        amplitude *= octave_amplitude;
        frequency *= octave_frequency;
    }
    double value = combination == 1 ? total * 0.5 : (total / std::max(max_amplitude, 1e-9) + 1) * 0.5;
    value = std::clamp(value, 0.0, 1.0);
    if (use_bias) {
        value = bias_function(bias, value);
    }
    if (use_gain) {
        value = gain_function(gain, value);
    }
    return value;
}

double TerrainBoundary::amount(double x, double z) const {
    switch (kind) {
    case Kind::circle: {
        const double d = std::hypot(x - center_x, z - center_z);
        if (d >= radius) {
            return 0;
        }
        const double feather_width = radius * feather_amount;
        return feather_width > 0 ? feathered(feather, (radius - d) / feather_width) : 1;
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
} // namespace swbfo::swg
