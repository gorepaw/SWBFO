#pragma once

// Per-frame client work moved out of GDScript because it was the
// interpreter's time, not the engine's (docs/ARCHITECTURE.md, "Language"):
// the soldier's aim modifier (rendering/soldier.gd's Aimer) and the weather's
// noise synth (rendering/weather.gd).

#include <godot_cpp/classes/audio_stream_generator_playback.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/skeleton3d.hpp>
#include <godot_cpp/classes/skeleton_modifier3d.hpp>
#include <godot_cpp/variant/packed_float64_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>

namespace swbfo::godot_bindings {

// The soldier's upper body each frame, after its animation: the aim's pitch
// down the spine, the legs turned toward the movement, first person's steady
// chest and arms about the eyes, the left hand onto the fore-grip (two-bone
// IK), the fingers closed, melee swings and blocks, bending to set a mine,
// and the head shrunk in first person. rendering/soldier.gd's Aimer extends
// it and finds the bones (setup); the steps are as that script had them.
class SwbfoBoneAimer : public godot::SkeletonModifier3D {
    GDCLASS(SwbfoBoneAimer, godot::SkeletonModifier3D)

public:
    // Per second, each of the two stages of the hips' average following them
    // (bug report 200).
    static constexpr double AVERAGE = 6.0;
    static constexpr double FIRST_PERSON_BEND = 0.3; // of the aim pitch the spine takes in first person
    static constexpr double KNUCKLE_CURL = 0.8;      // radians at the knuckle, fully curled (ASSUMPTION: by eye)
    static constexpr double MIDDLE_CURL = 0.9;       // and at the middle joint

    void _process_modification_with_delta(double delta) override;

    double view_rise(double look_pitch) const;

    // A finger to close toward its hand's hold point (right or left hand).
    void add_finger(bool right, int knuckle, int middle, double curl_scale);
    void clear_fingers();

    // Poses a bone so its skeleton-space transform is `target` (its scale kept).
    static void set_global(godot::Skeleton3D* skeleton, int bone, const godot::Transform3D& target);
    // Rotates a bone by `turn` in skeleton space, about its own origin.
    static void rotate_global(godot::Skeleton3D* skeleton, int bone, const godot::Basis& turn);
    static godot::Transform3D local_pose(godot::Skeleton3D* skeleton, int bone);

    // Properties (see soldier.gd for what each one means).
    void set_pitch(double v) { pitch_ = v; }
    double get_pitch() const { return pitch_; }
    void set_leg_yaw(double v) { leg_yaw_ = v; }
    double get_leg_yaw() const { return leg_yaw_; }
    void set_first_person(bool v) { first_person_ = v; averaged_ = false; }
    bool get_first_person() const { return first_person_; }
    void set_step(double v) { step_ = v; }
    double get_step() const { return step_; }
    void set_arms(const godot::Transform3D& v) { arms_ = v; }
    godot::Transform3D get_arms() const { return arms_; }
    void set_eye_local(const godot::Vector3& v) { eye_local_ = v; }
    godot::Vector3 get_eye_local() const { return eye_local_; }
    void set_eye_rise(double v) { eye_rise_ = v; }
    double get_eye_rise() const { return eye_rise_; }
    void set_look_down_lean(double v) { look_down_lean_ = v; }
    double get_look_down_lean() const { return look_down_lean_; }
    void set_grip(const godot::Variant& v);
    godot::Variant get_grip() const;
    void set_melee_swing(double v) { melee_swing_ = v; }
    double get_melee_swing() const { return melee_swing_; }
    void set_melee_block(bool v) { melee_block_ = v; }
    bool get_melee_block() const { return melee_block_; }
    void set_two_handed(bool v) { two_handed_ = v; }
    bool get_two_handed() const { return two_handed_; }
    void set_place(double v) { place_ = v; }
    double get_place() const { return place_; }
    void set_right_curl(double v) { right_curl_ = v; }
    double get_right_curl() const { return right_curl_; }
    void set_left_curl(double v) { left_curl_ = v; }
    double get_left_curl() const { return left_curl_; }
    void set_palm_left(const godot::Variant& v);
    godot::Variant get_palm_left() const;

    void set_spine(const godot::PackedInt32Array& v) { spine_ = v; }
    godot::PackedInt32Array get_spine() const { return spine_; }
    void set_clavicles(const godot::PackedInt32Array& v) { clavicles_ = v; }
    godot::PackedInt32Array get_clavicles() const { return clavicles_; }
    void set_left_arm(int v) { left_arm_ = v; }
    int get_left_arm() const { return left_arm_; }
    void set_left_forearm(int v) { left_forearm_ = v; }
    int get_left_forearm() const { return left_forearm_; }
    void set_left_wrist(int v) { left_wrist_ = v; }
    int get_left_wrist() const { return left_wrist_; }
    void set_right_arm(int v) { right_arm_ = v; }
    int get_right_arm() const { return right_arm_; }
    void set_right_forearm(int v) { right_forearm_ = v; }
    int get_right_forearm() const { return right_forearm_; }
    void set_hold_left(int v) { hold_left_ = v; }
    int get_hold_left() const { return hold_left_; }
    void set_hold_right(int v) { hold_right_ = v; }
    int get_hold_right() const { return hold_right_; }
    void set_root_bone(int v) { root_ = v; }
    int get_root_bone() const { return root_; }
    void set_head_bone(int v) { head_ = v; }
    int get_head_bone() const { return head_; }

protected:
    static void _bind_methods();

private:
    void grip_left(godot::Skeleton3D* skeleton);
    void curl(godot::Skeleton3D* skeleton, bool right, int hold, double amount);

    double pitch_ = 0.0;
    double leg_yaw_ = 0.0;
    bool first_person_ = false;
    double step_ = 0.0;
    godot::Transform3D arms_;
    godot::Vector3 eye_local_;
    double eye_rise_ = 0.0;
    double look_down_lean_ = 0.04;
    bool has_grip_ = false;
    godot::Vector3 grip_;
    double melee_swing_ = 0.0;
    bool melee_block_ = false;
    bool two_handed_ = false;
    double place_ = 0.0;
    double right_curl_ = 1.0;
    double left_curl_ = 0.0;
    bool has_palm_left_ = false;
    godot::Vector3 palm_left_;

    godot::PackedInt32Array spine_;
    godot::PackedInt32Array clavicles_;
    godot::PackedInt32Array finger_knuckles_[2]; // [0] right, [1] left
    godot::PackedInt32Array finger_middles_[2];
    godot::PackedFloat64Array finger_scales_[2];
    int left_arm_ = -1;
    int left_forearm_ = -1;
    int left_wrist_ = -1;
    int right_arm_ = -1;
    int right_forearm_ = -1;
    int hold_left_ = -1;
    int hold_right_ = -1;
    int root_ = -1;
    int head_ = -1;

    godot::Transform3D average_; // the hips, followed (the first stage)
    godot::Transform3D carry_;   // the first stage, followed: what the chest rides on
    bool averaged_ = false;
};

// The weather's sound (rendering/weather.gd): rain's hiss with droplet
// ticks, wind and sand's gusting rush, thunder's rumble under either, one
// sample at a time into an AudioStreamGenerator's playback. Same filters and
// levels as the script had.
class SwbfoNoiseSynth : public godot::RefCounted {
    GDCLASS(SwbfoNoiseSynth, godot::RefCounted)

public:
    // Fills every frame the playback has room for; returns the rumble left
    // (it fades over 3.5 s of samples).
    double fill(const godot::Ref<godot::AudioStreamGeneratorPlayback>& playback, bool rain, double gust,
                double rumble);
    void set_seed(int64_t seed) { state_ = uint64_t(seed) | 1u; }

protected:
    static void _bind_methods();

private:
    double next_unit(); // [0, 1)

    double noise_[3] = {0.0, 0.0, 0.0};
    uint64_t state_ = 0x853c49e6748fea9bULL;
};

} // namespace swbfo::godot_bindings
