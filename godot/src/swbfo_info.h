#pragma once

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/string.hpp>

namespace swbfo::godot_bindings {

// Build information from core/, exposed to Godot.
class SwbfoInfo : public godot::RefCounted {
    GDCLASS(SwbfoInfo, godot::RefCounted)

public:
    godot::String get_core_version() const;

    // Size of Godot's real_t in this extension: 8 in a double-precision build.
    int64_t get_real_size() const;

    // Ends the process there and then with exit code `code`, skipping
    // Godot's teardown (freeing the scene tree, its servers and caches one
    // by one: seconds after a session in the world). Only for once
    // everything that must be written is (ui/exit_screen.gd).
    static void exit_now(int64_t code);

protected:
    static void _bind_methods();
};

} // namespace swbfo::godot_bindings
