#pragma once

// The layout of what's drawn over heads (rendering/overhead_stack.gd), moved
// out of GDScript because it was the interpreter's time: a town's or a
// battle's every hologram, chevron and name gathered by body, sorted and
// stood one over another each frame. The rules are as that script had them,
// and it still says what they mean; it keeps the slots, the anchors' bodies
// and measuring a body (every couple of seconds), and calls this for the
// rest.

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/object.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>

namespace swbfo::godot_bindings {

class SwbfoOverheadStack : public godot::Object {
    GDCLASS(SwbfoOverheadStack, godot::Object)

public:
    // `item` in `anchor`'s stack at `slot`; called again, updated where it is.
    static void hold(godot::Node3D* anchor, godot::Node3D* item, int slot, double fallback_top, bool upright);
    static void release(godot::Node3D* item);
    static bool holds(godot::Node3D* item);
    // Where the layout last stood `item`'s middle, else `fallback`.
    static godot::Vector3 center_of(godot::Node3D* item, const godot::Vector3& fallback);
    // Over the top of `body`'s stack as last laid out, or null.
    static godot::Variant stack_top(godot::Node3D* body);
    // Every stack, each for its body's own camera. `measure`: a body ->
    // overhead_stack.gd's measure_body of it ({} with nothing drawn).
    static void layout_all(const godot::Callable& measure);
    // The top of `body` in the world, or null with nothing drawn there.
    static godot::Variant top_of(godot::Node3D* body, const godot::Callable& measure);
    // The world's height (m) the camera's view spans at `depth`.
    static double view_span(godot::Camera3D* camera, double depth);
    // How tall (m) `item` is drawn at `depth`.
    static double item_height(godot::Node3D* item, double depth);

protected:
    static void _bind_methods();
};

// The layout's own state let go of (the library's leaving).
void clear_overhead_stack();

} // namespace swbfo::godot_bindings
