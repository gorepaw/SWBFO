#include "swbfo/core/quest_looks.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <fstream>
#include <iterator>
#include <numbers>
#include <set>

#include "swbfo/core/hub.h"
#include "swbfo/core/json.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

namespace {

std::string read_text(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A template as the client keys it (hub_ui.gd _template_key): lower case,
// its file's "shared_" dropped.
std::string template_key(std::string_view look) {
    std::string out(look);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    const size_t slash = out.find_last_of('/');
    const size_t name = slash == std::string::npos ? 0 : slash + 1;
    if (out.compare(name, 7, "shared_") == 0) out.erase(name, 7);
    return out;
}

std::string trimmed(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

using Mat4 = std::array<double, 16>;  // column-major, as glTF's

Mat4 identity() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; }

Mat4 mul(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            double v = 0;
            for (int k = 0; k < 4; ++k) v += a[size_t(k * 4 + r)] * b[size_t(c * 4 + k)];
            out[size_t(c * 4 + r)] = v;
        }
    }
    return out;
}

double number_at(const Json* array, size_t i, double fallback) {
    return array != nullptr && i < array->items.size() ? array->items[i].number : fallback;
}

Mat4 node_matrix(const Json& node) {
    if (const Json* m = node.get("matrix"); m != nullptr && m->items.size() == 16) {
        Mat4 out{};
        for (size_t i = 0; i < 16; ++i) out[i] = m->items[i].number;
        return out;
    }
    const Json* t = node.get("translation");
    const Json* r = node.get("rotation");
    const Json* s = node.get("scale");
    const double x = number_at(r, 0, 0), y = number_at(r, 1, 0), z = number_at(r, 2, 0), w = number_at(r, 3, 1);
    const double sx = number_at(s, 0, 1), sy = number_at(s, 1, 1), sz = number_at(s, 2, 1);
    return {(1 - 2 * (y * y + z * z)) * sx, (2 * (x * y + z * w)) * sx, (2 * (x * z - y * w)) * sx, 0,
            (2 * (x * y - z * w)) * sy, (1 - 2 * (x * x + z * z)) * sy, (2 * (y * z + x * w)) * sy, 0,
            (2 * (x * z + y * w)) * sz, (2 * (y * z - x * w)) * sz, (1 - 2 * (x * x + y * y)) * sz, 0,
            number_at(t, 0, 0), number_at(t, 1, 0), number_at(t, 2, 0), 1};
}

} // namespace

double ModelBounds::largest() const {
    const Vec3 s = size();
    return std::max({s.x, s.y, s.z});
}

std::optional<ModelBounds> gltf_bounds(const std::filesystem::path& gltf) {
    const std::string text = read_text(gltf);
    if (text.empty()) return std::nullopt;
    Json doc;
    try {
        doc = JsonReader(text).read();
    } catch (const std::exception&) {
        return std::nullopt;
    }
    const Json* nodes = doc.get("nodes");
    const Json* meshes = doc.get("meshes");
    const Json* accessors = doc.get("accessors");
    const Json* scenes = doc.get("scenes");
    if (nodes == nullptr || meshes == nullptr || accessors == nullptr) return std::nullopt;
    ModelBounds out{{1e300, 1e300, 1e300}, {-1e300, -1e300, -1e300}};
    bool any = false;
    std::set<size_t> seen;  // (a node in a cycle, from a bad file)
    const auto walk = [&](auto&& self, size_t index, const Mat4& parent) -> void {
        if (index >= nodes->items.size() || !seen.insert(index).second) return;
        const Json& node = nodes->items[index];
        const Mat4 m = mul(parent, node_matrix(node));
        if (const Json* mesh = node.get("mesh"); mesh != nullptr && size_t(mesh->number) < meshes->items.size()) {
            const Json* primitives = meshes->items[size_t(mesh->number)].get("primitives");
            for (const Json& p : primitives != nullptr ? primitives->items : std::vector<Json>{}) {
                const Json* attributes = p.get("attributes");
                const Json* position = attributes != nullptr ? attributes->get("POSITION") : nullptr;
                if (position == nullptr || size_t(position->number) >= accessors->items.size()) continue;
                const Json& a = accessors->items[size_t(position->number)];
                const Json* lo = a.get("min");
                const Json* hi = a.get("max");
                if (lo == nullptr || hi == nullptr || lo->items.size() != 3 || hi->items.size() != 3) continue;
                for (int corner = 0; corner < 8; ++corner) {
                    const double v[3] = {(corner & 1 ? hi : lo)->items[0].number, (corner & 2 ? hi : lo)->items[1].number,
                                         (corner & 4 ? hi : lo)->items[2].number};
                    double w[3];
                    for (int r = 0; r < 3; ++r) {
                        w[r] = m[size_t(r)] * v[0] + m[size_t(4 + r)] * v[1] + m[size_t(8 + r)] * v[2] + m[size_t(12 + r)];
                    }
                    out.lo = {std::min(out.lo.x, w[0]), std::min(out.lo.y, w[1]), std::min(out.lo.z, w[2])};
                    out.hi = {std::max(out.hi.x, w[0]), std::max(out.hi.y, w[1]), std::max(out.hi.z, w[2])};
                    any = true;
                }
            }
        }
        if (const Json* children = node.get("children")) {
            for (const Json& c : children->items) self(self, size_t(c.number), m);
        }
    };
    std::vector<size_t> roots;
    const Json* scene_index = doc.get("scene");
    const size_t scene = scene_index != nullptr ? size_t(scene_index->number) : 0;
    if (scenes != nullptr && scene < scenes->items.size()) {
        if (const Json* list = scenes->items[scene].get("nodes")) {
            for (const Json& n : list->items) roots.push_back(size_t(n.number));
        }
    } else {
        for (size_t i = 0; i < nodes->items.size(); ++i) roots.push_back(i);
    }
    for (const size_t root : roots) walk(walk, root, identity());
    if (!any) return std::nullopt;
    return out;
}

LookModels::LookModels(const std::filesystem::path& bake) {
    std::filesystem::path file = bake;
    file += ".objects.json";
    const std::string text = read_text(file);
    if (text.empty()) return;
    Json doc;
    try {
        doc = JsonReader(text).read();
    } catch (const std::exception&) {
        return;
    }
    const std::filesystem::path dir = bake.parent_path();
    const auto take = [&](const Json* list, bool placed) {
        for (const Json& object : list != nullptr ? list->items : std::vector<Json>{}) {
            if (placed) {
                bool skip = false;
                for (const char* flag : {"building", "particles", "creature"}) {
                    if (const Json* f = object.get(flag); f != nullptr && f->number != 0) skip = true;
                }
                if (skip) continue;
            }
            const Json* tpl = object.get("template");
            const Json* model = object.get("model");
            if (tpl == nullptr || model == nullptr || model->text.empty()) continue;
            models_.try_emplace(template_key(tpl->text), dir / model->text);
        }
    };
    take(doc.get("objects"), true);
    take(doc.get("looks"), false);
}

std::filesystem::path LookModels::model_for(std::string_view look) const {
    while (!look.empty()) {
        const size_t semi = look.find(';');
        const std::string one = trimmed(look.substr(0, semi));
        if (!one.empty()) {
            if (const auto it = models_.find(template_key(one)); it != models_.end()) return it->second;
        }
        look = semi == std::string_view::npos ? std::string_view() : look.substr(semi + 1);
    }
    return {};
}

namespace {

// Its nearest side, out from where it stands (flat): within reach of it
// from outside it there.
double nearest_side(const ModelBounds& b) { return std::min({-b.lo.x, b.hi.x, -b.lo.z, b.hi.z}); }

double inside_reach(double reach) { return std::max(reach - quest_object_body, 0.5); }

} // namespace

std::string quest_object_size_fault(const ModelBounds& bounds, double reach) {
    const double largest = bounds.largest();
    if (largest > quest_object_most) return std::format("giant: {:.1f} m (most {:.0f} m)", largest, quest_object_most);
    if (largest < quest_object_least) return std::format("tiny: {:.2f} m (least {:.2f} m)", largest, quest_object_least);
    if (const double side = nearest_side(bounds); side > inside_reach(reach)) {
        return std::format("used from inside it: its nearest side {:.1f} m out, reach {:.1f} m", side, reach);
    }
    return {};
}

double quest_object_fit_scale(const ModelBounds& bounds, double reach) {
    const double largest = bounds.largest();
    if (largest <= 0) return 1;
    if (largest < quest_object_least) return quest_object_least / largest;
    double scale = std::min(1.0, quest_object_most / largest);
    if (const double side = nearest_side(bounds); side > 0) scale = std::min(scale, inside_reach(reach) / side);
    return scale;
}

Vec3 quest_object_floor(const World& world, Vec3 at, bool has_height) {
    if (has_height) {
        // The floor at or below its height (a cave's floor slopes; a bunker
        // room's height is its doors').
        const Vec3 top{at.x, at.y + 1.5, at.z}, bottom{at.x, at.y - 30.0, at.z};
        if (const auto t = world.raycast(top, bottom)) return top + (bottom - top) * *t;
        return at;
    }
    return placed_floor(world, at.x, at.z);
}

Vec3 placed_floor(const World& world, double x, double z) {
    const Vec3 at{x, 0, z};
    const double terrain = world.terrain().height_at(at.x, at.z);
    const double reach = terrain >= 0 && terrain < 6.0 ? 7.8 : terrain + 1.8;
    // The first surface down from there (a step over it, as the hub's
    // ground_at) with room over it: not a ledge inside a model (Mos Eisley's
    // mockup moisture harvesters have one 3 m up, half a meter under their
    // tops), but the top of a low one (a harvester's base) is fine.
    const Vec3 bottom{at.x, terrain - 0.5, at.z};
    Vec3 from{at.x, reach + 0.5, at.z};
    for (int tries = 0; tries < 8 && from.y > bottom.y; ++tries) {
        const auto t = world.raycast(from, bottom);
        if (!t) break;
        const double y = from.y + (bottom.y - from.y) * *t;
        if (!world.raycast({at.x, y + 0.2, at.z}, {at.x, y + quest_object_headroom, at.z})) {
            return {at.x, y, at.z};
        }
        from.y = y - 0.05;
    }
    return {at.x, terrain, at.z};
}

QuestObjectStand quest_object_against_wall(const World& world, Vec3 floor_at) {
    QuestObjectStand out{floor_at};
    const auto cast = [&](Vec3 from, Vec3 way, double length) -> std::optional<double> {
        if (const auto t = world.raycast(from, from + way * length)) return *t * length;
        return std::nullopt;
    };
    double nearest = quest_wall_reach;
    Vec3 toward{};
    bool found = false;
    for (int k = 0; k < 32; ++k) {
        const double a = k * 2 * std::numbers::pi / 32;
        const Vec3 way{std::cos(a), 0, std::sin(a)};
        const Vec3 from = floor_at + Vec3{0, 0.9, 0};
        const auto d = cast(from, way, quest_wall_reach);
        if (!d || *d >= nearest) continue;
        // As wide as it: both its sides reach a wall too.
        const Vec3 side = Vec3{-way.z, 0, way.x} * quest_wall_half_width;
        if (!cast(from + side, way, quest_wall_reach + 0.5) || !cast(from - side, way, quest_wall_reach + 0.5)) continue;
        nearest = *d;
        toward = way;
        found = true;
    }
    if (!found) return out;
    // How far back it can go: the least room behind it at three heights,
    // its middle and both sides.
    const Vec3 side = Vec3{-toward.z, 0, toward.x} * quest_wall_half_width;
    double room = quest_wall_reach;
    for (const double h : {0.3, 0.9, 1.5}) {
        for (const Vec3 across : {Vec3{}, side, side * -1.0}) {
            const auto d = cast(floor_at + Vec3{0, h, 0} + across, toward, quest_wall_reach);
            room = std::min(room, d ? *d : quest_wall_reach);
        }
    }
    const double back = std::clamp(room - quest_wall_gap, 0.0, quest_wall_reach);
    Vec3 at = floor_at + toward * back;
    // The floor there (a cave's rises to its walls).
    const Vec3 top = at + Vec3{0, 1.0, 0};
    if (const auto t = world.raycast(top, top + Vec3{0, -2.0, 0})) {
        at = top + Vec3{0, -2.0 * *t, 0};
    } else {
        at = floor_at;  // (no floor under it there: where it was)
    }
    out.at = at;
    out.yaw = std::atan2(-toward.x, -toward.z);
    out.against_wall = true;
    out.toward = toward;
    return out;
}

std::vector<QuestObjectSpot> quest_object_spots(const HubConfig& hub, std::string_view planet,
                                                std::string_view instance) {
    std::vector<QuestObjectSpot> out;
    QuestBook book = hub.quests;
    book.set_planet(planet);
    book.set_instance(instance);
    for (const QuestDef& def : book.quests()) {
        for (size_t s = 0; s < def.steps.size(); ++s) {
            const QuestStep& step = def.steps[s];
            if (step.kind != QuestStepKind::use || !book.here(step)) continue;
            if (!instance.empty() && step.aboard.empty()) continue;  // (the planet's own: its hub has them)
            std::set<std::pair<std::string, std::string>> listed;  // (one line per object of a kind)
            for (size_t i = 0; i < step.spots.size(); ++i) {
                const std::string& name = QuestBook::object_name(step, int(i));
                const std::string& look = QuestBook::object_look(step, int(i));
                if (!listed.insert({name, look}).second) continue;
                out.push_back({std::format("{} step {}", def.id, s + 1), name, look, step.radius});
            }
        }
    }
    for (const MapGate& gate : hub.gates) {
        if (!gate.has_panel) continue;
        // (A panel is used from 4 m: SwbfoClient::get_gate_panels.)
        out.push_back({"panel " + gate.name, gate.name, gate.panel_look, 4.0});
    }
    return out;
}

} // namespace swbfo::core
