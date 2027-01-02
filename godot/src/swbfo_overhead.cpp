#include "swbfo_overhead.h"

#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/sprite3d.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/theme_db.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/object.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <vector>

using namespace godot;

namespace swbfo::godot_bindings {

namespace {

// As overhead_stack.gd's constants of these names.
constexpr double GAP_SCREEN = 0.005;
constexpr double GAP_MIN = 0.05;
constexpr double BEHIND = 0.05;
constexpr double BEHIND_SIZED_AT = 1.0;
constexpr int64_t MEASURE_MS = 2000;

enum class Kind : uint8_t { hologram, sprite, label };

struct Item {
    uint64_t anchor = 0;
    uint64_t order = 0; // when it was first held: ties in a slot keep it
    int slot = 0;
    double fallback = 0;
    bool upright = false;
    Kind kind = Kind::hologram;
    bool placed = false;
    Vector3 center;
};

// A body's measure_body, kept MEASURE_MS.
struct Measure {
    int64_t at = 0;
    bool drawn = false;
    double top = 0;
    uint64_t skeleton = 0; // 0: no head near its top
    int head = -1;
    double rise = 0;
};

// One held item this frame, its stack's body by its place in the pass.
struct Entry {
    uint64_t body = 0;
    Node3D* body_node = nullptr;
    Node3D* node = nullptr;
    Item* item = nullptr;
    bool hidden = false;
};

struct State {
    std::unordered_map<uint64_t, Item> items;
    std::unordered_map<uint64_t, Vector3> tops;
    std::unordered_map<uint64_t, Measure> measures;
    std::vector<Entry> entries; // (kept for its room)
    uint64_t next_order = 1;
    int64_t pruned_at = 0;
};

State& state() {
    static State s;
    return s;
}

struct Names {
    StringName height{"overhead_height"};
    StringName lift{"overhead_lift"};
    StringName body{"overhead_body"};
    StringName place_hidden{"overhead_place_hidden"};
};

// (Made on first use, once the engine's up, and freed with the library.)
Names* names_ = nullptr;

const Names& names() {
    if (names_ == nullptr) {
        names_ = new Names();
    }
    return *names_;
}

// The node of an id that was a Node3D's when it was kept (an id is never
// another object's, so its class needn't be asked: cast_to looks it up by
// name). Null once it's freed.
Node3D* node_of(uint64_t id) {
    return static_cast<Node3D*>(ObjectDB::get_instance(id));
}

Kind kind_of(Node3D* item) {
    if (Object::cast_to<Sprite3D>(item) != nullptr) {
        return Kind::sprite;
    }
    return Object::cast_to<Label3D>(item) != nullptr ? Kind::label : Kind::hologram;
}

double sprite_pixels(const Sprite3D* sprite) {
    if (sprite->is_region_enabled()) {
        return sprite->get_region_rect().size.y;
    }
    const Ref<Texture2D> texture = sprite->get_texture();
    return texture.is_valid() ? double(texture->get_height()) : 0.0;
}

double label_pixels(const Label3D* label) {
    Ref<Font> font = label->get_font();
    if (font.is_null()) {
        font = ThemeDB::get_singleton()->get_fallback_font();
    }
    const int64_t lines = label->get_text().count("\n") + 1;
    const double line = font.is_valid() ? double(font->get_height(label->get_font_size())) : label->get_font_size();
    return lines * line + (lines - 1) * double(label->get_line_spacing()) + label->get_outline_size();
}

// An item drawn: how tall, and for a sprite or label how far its bottom is
// under its position (both m, at `depth`).
struct Drawn {
    double tall = 0;
    double lower = 0;
};

Drawn measure_item(Node3D* item, Kind kind, double depth) {
    Drawn out;
    if (kind == Kind::sprite) {
        const Sprite3D* sprite = static_cast<Sprite3D*>(item);
        const double per_pixel =
            double(sprite->get_pixel_size()) * (sprite->get_draw_flag(SpriteBase3D::FLAG_FIXED_SIZE) ? depth : 1.0);
        const double pixels = sprite_pixels(sprite);
        out.tall = pixels * per_pixel;
        out.lower = (double(sprite->get_offset().y) - (sprite->is_centered() ? pixels * 0.5 : 0.0)) * per_pixel;
    } else if (kind == Kind::label) {
        const Label3D* label = static_cast<Label3D*>(item);
        const double per_pixel =
            double(label->get_pixel_size()) * (label->get_draw_flag(Label3D::FLAG_FIXED_SIZE) ? depth : 1.0);
        const double pixels = label_pixels(label);
        out.tall = pixels * per_pixel;
        double lower = label->get_offset().y;
        const VerticalAlignment alignment = label->get_vertical_alignment();
        if (alignment == VERTICAL_ALIGNMENT_TOP || alignment == VERTICAL_ALIGNMENT_FILL) {
            lower -= pixels;
        } else if (alignment != VERTICAL_ALIGNMENT_BOTTOM) {
            lower -= pixels * 0.5;
        }
        out.lower = lower * per_pixel;
    } else {
        // (A hologram turns about its upright: room for its near edge.)
        const double tall = item->get_meta(names().height, 0.0);
        out.tall = tall * depth / std::max(depth - tall * 0.5, depth * 0.5);
        out.lower = -out.tall * 0.5;
    }
    return out;
}

const Measure& measured(Node3D* body, uint64_t id, const Callable& measure) {
    const int64_t now = int64_t(Time::get_singleton()->get_ticks_msec());
    const auto found = state().measures.find(id);
    if (found != state().measures.end() && now - found->second.at < MEASURE_MS) {
        return found->second;
    }
    const Dictionary d = measure.call(body);
    Measure m;
    m.at = now - int64_t(id % 500); // (spread out: not every body on the same frame)
    m.drawn = !d.is_empty();
    if (m.drawn) {
        m.top = d["top"];
        if (d.has("head")) {
            m.skeleton = uint64_t(int64_t(d["skeleton"]));
            m.head = d["head"];
            m.rise = d["rise"];
        }
    }
    return state().measures[id] = m;
}

bool top(Node3D* body, uint64_t id, const Callable& measure, Vector3& out) {
    const Measure m = measured(body, id, measure);
    if (!m.drawn) {
        return false;
    }
    const Transform3D at = body->get_global_transform();
    const double scale_y = at.basis.get_column(1).length();
    if (m.skeleton != 0) {
        if (const Skeleton3D* bones = static_cast<Skeleton3D*>(ObjectDB::get_instance(m.skeleton))) {
            const Vector3 head = bones->get_global_transform().xform(bones->get_bone_global_pose(m.head).origin);
            out = Vector3(at.origin.x, head.y + m.rise * scale_y, at.origin.z);
            return true;
        }
    }
    out = Vector3(at.origin.x, at.origin.y + m.top * scale_y, at.origin.z);
    return true;
}

// What a camera's layout needs of it, read once a pass.
struct View {
    Camera3D* camera = nullptr;
    bool orthogonal = false;
    double size = 0;
    double span = 0; // the view's height at 1 m
    Transform3D to_view;
    Vector3 up;

    explicit View(Camera3D* c) : camera(c) {
        if (c == nullptr) {
            return;
        }
        const Transform3D at = c->get_global_transform();
        orthogonal = c->get_projection() == Camera3D::PROJECTION_ORTHOGONAL;
        size = c->get_size();
        span = 2.0 * std::tan(Math::deg_to_rad(double(c->get_fov())) * 0.5);
        to_view = at.affine_inverse();
        up = at.basis.get_column(1).normalized();
    }
    double depth(const Vector3& point) const { return orthogonal ? size * 0.5 : -double(to_view.xform(point).z); }
    double span_at(double depth) const { return orthogonal ? size : span * depth; }
};

// One body's stack: entries [first, last), bottom up.
void layout(const Entry* first, const Entry* last, const View& view, const Callable& measure) {
    Node3D* body = first->body_node;
    bool upright = false;
    double low = std::numeric_limits<double>::infinity();
    for (const Entry* e = first; e != last; ++e) {
        upright = upright || e->item->upright;
        low = std::min(low, e->item->fallback);
    }
    Vector3 base;
    const bool has_top = !upright && top(body, first->body, measure, base);
    if (!has_top) {
        base = body->get_global_position() + Vector3(0, 1, 0) * low;
    }
    double depth = view.depth(base);
    if (depth <= BEHIND) {
        depth = std::max(std::abs(depth), BEHIND_SIZED_AT); // (behind the camera: overhead_stack.gd says why)
    }
    const Vector3 dir = upright ? Vector3(0, 1, 0) : view.up;
    const double between = GAP_SCREEN * view.span_at(depth);
    double cursor = has_top ? std::max(GAP_MIN, between) : 0.0;
    bool any_shown = false;
    for (const Entry* e = first; e != last; ++e) {
        const Drawn drawn = measure_item(e->node, e->item->kind, depth);
        if (!e->hidden) {
            any_shown = true;
            if (e->node->has_meta(names().lift)) {
                cursor += double(e->node->get_meta(names().lift)) * drawn.tall;
            }
        }
        e->node->set_global_position(base + dir * (cursor - drawn.lower));
        if (e->hidden) {
            continue; // (where it would stand, taking no room)
        }
        e->item->center = base + dir * (cursor + drawn.tall * 0.5);
        e->item->placed = true;
        cursor += drawn.tall + between;
    }
    if (any_shown) {
        state().tops[first->body] = base + dir * cursor;
    }
}

} // namespace

void SwbfoOverheadStack::hold(Node3D* anchor, Node3D* item, int slot, double fallback_top, bool upright) {
    if (anchor == nullptr || item == nullptr) {
        return;
    }
    Item& held = state().items[item->get_instance_id()];
    if (held.order == 0) {
        held.order = state().next_order++;
        held.kind = kind_of(item);
    }
    held.anchor = anchor->get_instance_id();
    held.slot = slot;
    held.fallback = fallback_top;
    held.upright = upright;
}

void SwbfoOverheadStack::release(Node3D* item) {
    if (item != nullptr) {
        state().items.erase(item->get_instance_id());
    }
}

bool SwbfoOverheadStack::holds(Node3D* item) {
    return item != nullptr && state().items.contains(item->get_instance_id());
}

Vector3 SwbfoOverheadStack::center_of(Node3D* item, const Vector3& fallback) {
    if (item == nullptr) {
        return fallback;
    }
    const auto found = state().items.find(item->get_instance_id());
    return found != state().items.end() && found->second.placed ? found->second.center : fallback;
}

Variant SwbfoOverheadStack::stack_top(Node3D* body) {
    if (body != nullptr) {
        const auto found = state().tops.find(body->get_instance_id());
        if (found != state().tops.end()) {
            return found->second;
        }
    }
    return Variant();
}

void SwbfoOverheadStack::layout_all(const Callable& measure) {
    State& s = state();
    s.entries.clear();
    for (auto it = s.items.begin(); it != s.items.end();) {
        Node3D* node = node_of(it->first);
        Node3D* anchor = node != nullptr ? node_of(it->second.anchor) : nullptr;
        if (anchor == nullptr) {
            it = s.items.erase(it);
            continue;
        }
        Item& item = it->second;
        ++it;
        if (!node->is_inside_tree() || !anchor->is_inside_tree()) {
            continue;
        }
        const bool hidden = !node->is_visible_in_tree();
        if (hidden && !node->has_meta(names().place_hidden)) {
            continue;
        }
        // The body its anchor stands for (set_body), else the anchor.
        Entry entry{item.anchor, anchor, node, &item, hidden};
        if (anchor->has_meta(names().body)) {
            const uint64_t id = uint64_t(int64_t(anchor->get_meta(names().body)));
            Node3D* body = node_of(id);
            if (body != nullptr && body->is_inside_tree()) {
                entry.body = id;
                entry.body_node = body;
            }
        }
        s.entries.push_back(entry);
    }
    s.tops.clear();
    std::sort(s.entries.begin(), s.entries.end(), [](const Entry& a, const Entry& b) {
        if (a.body != b.body) {
            return a.body < b.body;
        }
        return a.item->slot != b.item->slot ? a.item->slot < b.item->slot : a.item->order < b.item->order;
    });
    // (Nearly always one viewport's camera: read once.)
    View view(nullptr);
    for (size_t i = 0; i < s.entries.size();) {
        size_t end = i + 1;
        while (end < s.entries.size() && s.entries[end].body == s.entries[i].body) {
            ++end;
        }
        Viewport* viewport = s.entries[i].body_node->get_viewport();
        Camera3D* camera = viewport != nullptr ? viewport->get_camera_3d() : nullptr;
        if (camera != nullptr) {
            if (camera != view.camera) {
                view = View(camera);
            }
            layout(&s.entries[i], s.entries.data() + end, view, measure);
        }
        i = end;
    }
    s.entries.clear();
    // Bodies gone since: their measures forgotten.
    const int64_t now = int64_t(Time::get_singleton()->get_ticks_msec());
    if (now - s.pruned_at > MEASURE_MS * 5) {
        s.pruned_at = now;
        std::erase_if(s.measures, [](const auto& kept) { return ObjectDB::get_instance(kept.first) == nullptr; });
    }
}

Variant SwbfoOverheadStack::top_of(Node3D* body, const Callable& measure) {
    Vector3 out;
    if (body == nullptr || !top(body, body->get_instance_id(), measure, out)) {
        return Variant();
    }
    return out;
}

double SwbfoOverheadStack::view_span(Camera3D* camera, double depth) {
    return camera != nullptr ? View(camera).span_at(depth) : 0.0;
}

double SwbfoOverheadStack::item_height(Node3D* item, double depth) {
    return item != nullptr ? measure_item(item, kind_of(item), depth).tall : 0.0;
}

void SwbfoOverheadStack::_bind_methods() {
    const StringName cls = "SwbfoOverheadStack";
    ClassDB::bind_static_method(cls, D_METHOD("hold", "anchor", "item", "slot", "fallback_top", "upright"),
                                &SwbfoOverheadStack::hold);
    ClassDB::bind_static_method(cls, D_METHOD("release", "item"), &SwbfoOverheadStack::release);
    ClassDB::bind_static_method(cls, D_METHOD("holds", "item"), &SwbfoOverheadStack::holds);
    ClassDB::bind_static_method(cls, D_METHOD("center_of", "item", "fallback"), &SwbfoOverheadStack::center_of);
    ClassDB::bind_static_method(cls, D_METHOD("stack_top", "body"), &SwbfoOverheadStack::stack_top);
    ClassDB::bind_static_method(cls, D_METHOD("layout_all", "measure"), &SwbfoOverheadStack::layout_all);
    ClassDB::bind_static_method(cls, D_METHOD("top_of", "body", "measure"), &SwbfoOverheadStack::top_of);
    ClassDB::bind_static_method(cls, D_METHOD("view_span", "camera", "depth"), &SwbfoOverheadStack::view_span);
    ClassDB::bind_static_method(cls, D_METHOD("item_height", "item", "depth"), &SwbfoOverheadStack::item_height);
}

void clear_overhead_stack() {
    state() = State{};
    delete names_;
    names_ = nullptr;
}

} // namespace swbfo::godot_bindings
