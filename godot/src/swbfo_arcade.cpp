#include "swbfo_arcade.h"

#include <algorithm>
#include <cmath>

#include <godot_cpp/core/class_db.hpp>

namespace swbfo::godot_bindings {

using core::Brickbreaker;
using godot::ClassDB;
using godot::D_METHOD;

namespace {

double pixels(int at) { return double(at) / Brickbreaker::one; }

godot::PackedByteArray bytes(std::span<const uint8_t> from) {
    godot::PackedByteArray out;
    out.resize(int64_t(from.size()));
    std::copy(from.begin(), from.end(), out.ptrw());
    return out;
}

} // namespace

void SwbfoBrickbreaker::start(int64_t seed) { game_ = Brickbreaker(uint64_t(seed)); }

int64_t SwbfoBrickbreaker::step(double want, bool press) {
    const int eighths = int(std::lround(std::clamp(want, 0.0, double(Brickbreaker::field_w)) * 8));
    game_.step(eighths, press);
    return core::arcade_step(eighths, press);
}

godot::PackedByteArray SwbfoBrickbreaker::bricks() const { return bytes(game_.bricks()); }
godot::PackedByteArray SwbfoBrickbreaker::riveted() const { return bytes(game_.riveted()); }

godot::PackedVector3Array SwbfoBrickbreaker::balls() const {
    godot::PackedVector3Array out;
    for (const Brickbreaker::Ball& b : game_.balls()) {
        out.push_back(godot::Vector3(pixels(b.x), pixels(b.y), b.angle / 256.0));
    }
    return out;
}

godot::Array SwbfoBrickbreaker::drops() const {
    godot::Array out;
    for (const Brickbreaker::Drop& d : game_.drops()) {
        out.push_back(godot::Array::make(godot::String::chr(d.kind), godot::Vector2(pixels(d.x), pixels(d.y))));
    }
    return out;
}

godot::PackedInt32Array SwbfoBrickbreaker::take_events() {
    godot::PackedInt32Array out;
    for (const Brickbreaker::Happened& h : game_.take_events()) {
        out.push_back(int32_t(h.what));
        out.push_back(h.at);
    }
    return out;
}

int64_t SwbfoBrickbreaker::wall_count() { return Brickbreaker::wall_count(); }
godot::String SwbfoBrickbreaker::wall_name(int64_t wall) {
    return Brickbreaker::wall_name(int(std::max<int64_t>(0, wall)));
}

void SwbfoBrickbreaker::caught(const godot::String& kind) {
    if (!kind.is_empty()) game_.caught(char(kind[0]));
}

void SwbfoBrickbreaker::_bind_methods() {
    ClassDB::bind_method(D_METHOD("start", "seed"), &SwbfoBrickbreaker::start);
    ClassDB::bind_method(D_METHOD("step", "want", "press"), &SwbfoBrickbreaker::step);
    ClassDB::bind_method(D_METHOD("phase"), &SwbfoBrickbreaker::phase);
    ClassDB::bind_method(D_METHOD("steps"), &SwbfoBrickbreaker::steps);
    ClassDB::bind_method(D_METHOD("score"), &SwbfoBrickbreaker::score);
    ClassDB::bind_method(D_METHOD("lives"), &SwbfoBrickbreaker::lives);
    ClassDB::bind_method(D_METHOD("wall"), &SwbfoBrickbreaker::wall);
    ClassDB::bind_method(D_METHOD("bricks_left"), &SwbfoBrickbreaker::bricks_left);
    ClassDB::bind_method(D_METHOD("chain"), &SwbfoBrickbreaker::chain);
    ClassDB::bind_method(D_METHOD("paddle"), &SwbfoBrickbreaker::paddle);
    ClassDB::bind_method(D_METHOD("paddle_width"), &SwbfoBrickbreaker::paddle_width);
    ClassDB::bind_method(D_METHOD("wide_seconds"), &SwbfoBrickbreaker::wide_seconds);
    ClassDB::bind_method(D_METHOD("speed"), &SwbfoBrickbreaker::speed);
    ClassDB::bind_method(D_METHOD("bricks"), &SwbfoBrickbreaker::bricks);
    ClassDB::bind_method(D_METHOD("riveted"), &SwbfoBrickbreaker::riveted);
    ClassDB::bind_method(D_METHOD("balls"), &SwbfoBrickbreaker::balls);
    ClassDB::bind_method(D_METHOD("drops"), &SwbfoBrickbreaker::drops);
    ClassDB::bind_method(D_METHOD("take_events"), &SwbfoBrickbreaker::take_events);
    ClassDB::bind_method(D_METHOD("caught", "kind"), &SwbfoBrickbreaker::caught);
    ClassDB::bind_static_method("SwbfoBrickbreaker", D_METHOD("wall_count"), &SwbfoBrickbreaker::wall_count);
    ClassDB::bind_static_method("SwbfoBrickbreaker", D_METHOD("wall_name", "wall"), &SwbfoBrickbreaker::wall_name);
    BIND_ENUM_CONSTANT(SERVE);
    BIND_ENUM_CONSTANT(PLAY);
    BIND_ENUM_CONSTANT(LOST);
    BIND_ENUM_CONSTANT(CLEARED);
    BIND_ENUM_CONSTANT(OVER);
    BIND_ENUM_CONSTANT(HIT_WALL);
    BIND_ENUM_CONSTANT(HIT_PADDLE);
    BIND_ENUM_CONSTANT(BRICK);
    BIND_ENUM_CONSTANT(CRACK);
    BIND_ENUM_CONSTANT(LAUNCH);
    BIND_ENUM_CONSTANT(POWER);
    BIND_ENUM_CONSTANT(LIFE);
    BIND_ENUM_CONSTANT(BALL_LOST);
    BIND_ENUM_CONSTANT(CLEAR);
    BIND_ENUM_CONSTANT(GAME_OVER);
}

} // namespace swbfo::godot_bindings
