#pragma once

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/string.hpp>

#include "swbfo/core/arcade.h"

namespace swbfo::godot_bindings {

// Brickbreaker's rules (core/arcade.h), for the cabinet to play and draw:
// the server plays the same game from the same seed and steps.
class SwbfoBrickbreaker : public godot::RefCounted {
    GDCLASS(SwbfoBrickbreaker, godot::RefCounted)

public:
    // In phase(), and take_events' kinds.
    enum Phase { SERVE, PLAY, LOST, CLEARED, OVER };
    enum Event { HIT_WALL, HIT_PADDLE, BRICK, CRACK, LAUNCH, POWER, LIFE, BALL_LOST, CLEAR, GAME_OVER };

    void start(int64_t seed);
    // One step: where the paddle's middle should be, in pixels, and whether
    // launch was pressed. What to tell the server (SwbfoClient::arcade_steps).
    int64_t step(double want, bool press);

    int64_t phase() const { return int64_t(game_.phase()); }
    int64_t steps() const { return game_.steps(); }
    int64_t score() const { return game_.score(); }
    int64_t lives() const { return game_.lives(); }
    int64_t wall() const { return game_.wall(); }
    int64_t bricks_left() const { return game_.bricks_left(); }
    int64_t chain() const { return game_.chain(); }
    double paddle() const { return double(game_.paddle()) / core::Brickbreaker::one; }
    double paddle_width() const { return game_.paddle_width(); }
    double wide_seconds() const { return double(game_.wide_steps()) / core::arcade_steps_per_second; }
    int64_t speed() const { return game_.speed(); }
    godot::PackedByteArray bricks() const;
    godot::PackedByteArray riveted() const;
    // Each ball: its corner, in pixels, and its way, in degrees clockwise from straight up.
    godot::PackedVector3Array balls() const;
    godot::Array drops() const;  // [[kind, its corner]]
    // What has happened since the last call: kind, brick, kind, brick...
    godot::PackedInt32Array take_events();

    static int64_t wall_count();
    static godot::String wall_name(int64_t wall);

    // For tests and screenshots: what a caught capsule does.
    void caught(const godot::String& kind);

protected:
    static void _bind_methods();

private:
    core::Brickbreaker game_{0};
};

} // namespace swbfo::godot_bindings

VARIANT_ENUM_CAST(swbfo::godot_bindings::SwbfoBrickbreaker::Phase);
VARIANT_ENUM_CAST(swbfo::godot_bindings::SwbfoBrickbreaker::Event);
