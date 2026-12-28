#pragma once

#include <string_view>

#include "swbfo/core/species.h"

namespace swbfo::core {

namespace net {
struct EntityState;
}
struct MoveParams;
struct MoveState;

// A droideka rolls curled into its ball faster than this on foot (as the
// client draws it: Soldier's DROIDEKA_ROLL_SPEED), and is hit as its ball
// (BodySize::ball, posed).
inline constexpr double ball_speed = 3.0;  // m/s

// A player character's body, as shots and hits see it (the owner,
// 2026-12-28: "have shots fire from each body's own eye height with hitboxes
// sized to match"): where its shots leave from, its eyes over its feet,
// standing and crouched; and the upright cylinder from its feet that bolts,
// blasts, blades and cones hit, its head the top `head` of it. A human's is
// Battlefront's soldier's (1.6 m eyes, 1.1 m crouched, 0.35 m round, 1.8 m
// tall, 1.3 m crouched, 0.3 m of head). A Galaxies species' is a human's
// scaled to its own height and girth, its height slider's too (species_body);
// a bodysuit's is its own model's (bodysuit_body), measured from the model
// as the client draws it (game/tests/body_size_test.gd checks the client's
// first-person camera stands at these eyes). The server and the client both
// take it from body_size, so the client aims from where the server fires.
// NPCs have their own (their spec's hit_radius and hit_height).
struct BodySize {
    double eye = 1.6;
    double crouched_eye = 1.1;
    double radius = 0.35;
    double height = 1.8;
    double crouched_height = 1.3;
    double head = 0.3;
    // A body that rolls as a ball (a droideka's), its radius (0: none).
    double ball = 0;

    double eye_at(bool crouched) const { return crouched ? crouched_eye : eye; }
    double top(bool crouched) const { return crouched ? crouched_height : height; }
    // How high on this body a point `human_y` up a human's is (a human's
    // chest at 1.2 m: a body half as tall, 0.6 m), by their heights.
    double at(double human_y) const;
    // As `state` has it now, for what hits it: a droideka rolling (on foot,
    // faster than ball_speed) a ball `ball` round and 2 x `ball` tall, no
    // head of its own (its shell all over); else itself. Its eyes (shots)
    // and walls (fit_move) don't change.
    BodySize posed(const MoveState& state) const;
    friend bool operator==(const BodySize&, const BodySize&) = default;
};
inline constexpr BodySize human_body{};

// How the world's walls, floors and ceilings stop a body (the owner,
// 2026-12-28): a human's MoveParams (0.3 m round, 1.8 m tall, walking under
// what's 1.5 m over its feet) scaled to `body`'s height and girth. A
// Wookiee's 2.14 m is stopped by a doorway's lintel or a ceiling a human
// walks under; a Yoda walks under a human's headroom. Within bounds:
// never under a crouched human's height (min_move_height) nor narrower than
// a human (a small body would slip through gaps Battlefront's and Galaxies'
// levels were built to stop a soldier at, into their insides), and never
// wider than max_move_radius (a droideka's spread legs, a Grievous's cape,
// would wedge it in Galaxies' cave tunnels and bots' routes, made for a
// human). A human's own are left exactly as they are. Crouching changes no
// one's (a human's never did: MoveParams has no crouched height). The
// server and the client's prediction both fit it (simulate_character).
inline constexpr double min_move_height = 1.3;  // m
inline constexpr double max_move_radius = 0.4;  // m
void fit_move(MoveParams& params, const BodySize& body);

// A bodysuit's own body, by its model (game/imported_assets/-relative, as an
// item's Model; a paint query after it is ignored), or null: one a human's
// size (most of Battlefront's soldiers and heroes).
const BodySize* bodysuit_body(std::string_view model);

// A species' body at a height slider (0..1; species_body).
BodySize species_body_size(Species species, Gender gender, double height_slider = 0.5);

// The height slider in a character's appearance JSON (its top-level
// "height", 0..1); 0.5 without one.
double appearance_height(std::string_view appearance_json);

// The body a character fights in: its bodysuit's, if what it wears
// (resolve_worn_models: "override:<model>?<paint>") is one; else its
// species' at its height.
BodySize body_size(Species species, Gender gender, std::string_view appearance_json, std::string_view worn);
// A snapshot's player or bot (its species, gender, appearance and worn).
BodySize body_size(const net::EntityState& entity);

} // namespace swbfo::core
