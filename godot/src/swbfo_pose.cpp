#include "swbfo_pose.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace swbfo::godot_bindings {

namespace {
constexpr double kPi = 3.14159265358979323846;
} // namespace

// --- SwbfoBoneAimer -----------------------------------------------------

Transform3D SwbfoBoneAimer::local_pose(Skeleton3D* skeleton, int bone) {
    return Transform3D(Basis(skeleton->get_bone_pose_rotation(bone)).scaled(skeleton->get_bone_pose_scale(bone)),
                       skeleton->get_bone_pose_position(bone));
}

void SwbfoBoneAimer::set_global(Skeleton3D* skeleton, int bone, const Transform3D& target) {
    const int parent = skeleton->get_bone_parent(bone);
    const Transform3D parent_pose = parent >= 0 ? skeleton->get_bone_global_pose(parent) : Transform3D();
    const Transform3D local = parent_pose.affine_inverse() * target;
    skeleton->set_bone_pose_position(bone, local.origin);
    skeleton->set_bone_pose_rotation(bone, local.basis.get_rotation_quaternion());
}

void SwbfoBoneAimer::rotate_global(Skeleton3D* skeleton, int bone, const Basis& turn) {
    const int parent = skeleton->get_bone_parent(bone);
    const Basis parent_basis = parent >= 0 ? skeleton->get_bone_global_pose(parent).basis : Basis();
    const Basis local(skeleton->get_bone_pose_rotation(bone));
    const Basis rotated = parent_basis.inverse() * turn * parent_basis * local;
    skeleton->set_bone_pose_rotation(bone, rotated.get_rotation_quaternion());
}

double SwbfoBoneAimer::view_rise(double look_pitch) const {
    return eye_rise_ + look_down_lean_ * std::max(0.0, -std::sin(look_pitch));
}

void SwbfoBoneAimer::add_finger(bool right, int knuckle, int middle, double curl_scale) {
    const int side = right ? 0 : 1;
    finger_knuckles_[side].push_back(knuckle);
    finger_middles_[side].push_back(middle);
    finger_scales_[side].push_back(curl_scale);
}

void SwbfoBoneAimer::clear_fingers() {
    for (int side = 0; side < 2; ++side) {
        finger_knuckles_[side].clear();
        finger_middles_[side].clear();
        finger_scales_[side].clear();
    }
}

void SwbfoBoneAimer::set_grip(const Variant& v) {
    has_grip_ = v.get_type() == Variant::VECTOR3;
    grip_ = has_grip_ ? Vector3(v) : Vector3();
}

Variant SwbfoBoneAimer::get_grip() const {
    return has_grip_ ? Variant(grip_) : Variant();
}

void SwbfoBoneAimer::set_palm_left(const Variant& v) {
    has_palm_left_ = v.get_type() == Variant::VECTOR3;
    palm_left_ = has_palm_left_ ? Vector3(v) : Vector3();
}

Variant SwbfoBoneAimer::get_palm_left() const {
    return has_palm_left_ ? Variant(palm_left_) : Variant();
}

void SwbfoBoneAimer::_process_modification_with_delta(double delta) {
    Skeleton3D* skeleton = get_skeleton();
    if (skeleton == nullptr || spine_.is_empty()) {
        return;
    }
    const int64_t spine_count = spine_.size();
    const bool steady = first_person_ && root_ >= 0;
    if (steady) {
        const Transform3D hips = skeleton->get_bone_global_pose(root_);
        if (!averaged_) {
            average_ = hips;
            carry_ = hips;
            averaged_ = true;
        }
        const double f = std::min(1.0, AVERAGE * delta);
        average_ = Transform3D(average_.basis.slerp(hips.basis, f).orthonormalized(),
                               average_.origin.lerp(hips.origin, f));
        carry_ = Transform3D(carry_.basis.slerp(average_.basis, f).orthonormalized(),
                             carry_.origin.lerp(average_.origin, f));
    }
    // Legs: turn the hips toward the movement; the spine turns back (in
    // first person the chest is set from the average below instead).
    if (root_ >= 0 && std::abs(leg_yaw_) > 0.001) {
        rotate_global(skeleton, root_, Basis(Vector3::UP, leg_yaw_));
        if (!steady) {
            rotate_global(skeleton, spine_[0], Basis(Vector3::UP, -leg_yaw_));
        }
    }
    if (steady) {
        // The chest where it sits on the averaged hips.
        const Transform3D carried(carry_.basis, carry_.origin + Vector3::UP * step_);
        set_global(skeleton, spine_[0], carried * local_pose(skeleton, spine_[0]));
    }
    // Aim: the model faces +Z, so raising the aim turns about -X. In first
    // person the spine takes only some of it; the arms turn the rest about
    // the eyes.
    const double bend = pitch_ * (steady ? FIRST_PERSON_BEND : 1.0);
    const Basis share(Vector3::RIGHT, -bend / double(spine_count));
    for (int64_t i = 0; i < spine_count; ++i) {
        rotate_global(skeleton, spine_[i], share);
    }
    if (steady && head_ >= 0) {
        const Vector3 eyes = skeleton->get_bone_global_pose(head_).origin;
        const Transform3D about(Basis(Vector3::RIGHT, -bend), eyes);
        const Basis turn(Vector3::RIGHT, bend - pitch_);
        const Transform3D move =
            about * Transform3D(turn, turn.xform(Vector3::UP) * view_rise(pitch_)) * arms_ * about.affine_inverse();
        for (int64_t i = 0; i < clavicles_.size(); ++i) {
            const int bone = clavicles_[i];
            set_global(skeleton, bone, move * skeleton->get_bone_global_pose(bone));
        }
    }
    // A two-handed swing turns the chest; setting a mine down bends it forward.
    if (two_handed_ && melee_swing_ > 0.0 && !melee_block_) {
        const double chop = std::sin(melee_swing_ * kPi);
        rotate_global(skeleton, spine_[spine_count - 1],
                      Basis(Vector3::UP, 0.8 * chop) * Basis(Vector3::RIGHT, 0.5 * chop));
    }
    if (place_ > 0.0) {
        const double bow = std::sin(place_ * kPi) * 0.55;
        const Basis bow_share(Vector3::RIGHT, bow / double(spine_count));
        for (int64_t i = 0; i < spine_count; ++i) {
            rotate_global(skeleton, spine_[i], bow_share);
        }
    }
    grip_left(skeleton);
    curl(skeleton, true, hold_right_, right_curl_);
    curl(skeleton, false, hold_left_, has_grip_ ? left_curl_ : 0.0);
    if (melee_block_ && right_arm_ >= 0) {
        rotate_global(skeleton, right_arm_, Basis(Vector3::UP, 0.7) * Basis(Vector3::RIGHT, -0.55));
        if (right_forearm_ >= 0) {
            rotate_global(skeleton, right_forearm_, Basis(Vector3::UP, 0.45));
        }
    } else if (melee_swing_ > 0.0 && right_arm_ >= 0 && !two_handed_) {
        const double arc = std::sin(melee_swing_ * kPi);
        rotate_global(skeleton, right_arm_, Basis(Vector3::RIGHT, -0.9 * arc) * Basis(Vector3::UP, 0.85 * arc));
    }
    // Shrinks the head and whatever is worn on it (helmet, hair).
    if (head_ >= 0) {
        skeleton->set_bone_pose_scale(head_, Vector3(1, 1, 1) * (first_person_ ? 0.001 : 1.0));
        // Read now: once the modifiers are done the poses go back to the
        // animation's.
        eye_local_ = skeleton->get_bone_global_pose(head_).origin;
    }
}

// The left hand onto the weapon's fore-grip: two-bone IK on the upper arm and
// forearm, bending in the plane the animation bends them in, the hand turned
// as the animation has it (bug reports 67, 113, 140).
void SwbfoBoneAimer::grip_left(Skeleton3D* skeleton) {
    if (!has_grip_ || left_arm_ < 0 || left_forearm_ < 0 || left_wrist_ < 0 || hold_right_ < 0) {
        return;
    }
    const Transform3D right_hold = skeleton->get_bone_global_pose(hold_right_);
    Vector3 target = right_hold.xform(grip_);
    const Transform3D wrist_pose = skeleton->get_bone_global_pose(left_wrist_);
    Vector3 wrist = wrist_pose.origin;
    const Basis hand = wrist_pose.basis;
    if (hold_left_ >= 0) {
        target -= skeleton->get_bone_global_pose(hold_left_).origin - wrist; // where the palm grips
    } else if (has_palm_left_) {
        target -= wrist_pose.xform(palm_left_) - wrist;
    }
    const Vector3 a = skeleton->get_bone_global_pose(left_arm_).origin;
    const Vector3 b = skeleton->get_bone_global_pose(left_forearm_).origin;
    const double upper = (b - a).length();
    const double lower = (wrist - b).length();
    if (upper < 1e-4 || lower < 1e-4) {
        return;
    }
    // Out of reach: the hand slides back along the barrel to where it
    // reaches, no further back than the right hand (bug report 113).
    const double longest = upper + lower - 0.01;
    const Vector3 from_shoulder = target - a;
    if (from_shoulder.length() > longest) {
        const Vector3 along = right_hold.basis.get_column(2).normalized();
        const double ahead = from_shoulder.dot(along);
        const double room = ahead * ahead - (from_shoulder.length_squared() - longest * longest);
        const double back = room >= 0.0 ? ahead - std::sqrt(room) : ahead;
        target -= along * std::clamp(back, 0.0, std::max(0.0, double(grip_.z)));
    }
    const double reach =
        std::clamp(double((target - a).length()), std::abs(upper - lower) + 1e-3, upper + lower - 1e-3);
    // The elbow: open or close it to the reach.
    Vector3 normal = (a - b).cross(wrist - b);
    if (normal.length() < 1e-6) {
        normal = Vector3::RIGHT;
    }
    normal = normal.normalized();
    const double now = (a - b).angle_to(wrist - b);
    const double wanted =
        std::acos(std::clamp((upper * upper + lower * lower - reach * reach) / (2.0 * upper * lower), -1.0, 1.0));
    double turn = now - wanted;
    const Vector3 tried = b + Basis(normal, turn).xform(wrist - b);
    const Vector3 other = b + Basis(normal, -turn).xform(wrist - b);
    if (std::abs((other - a).length() - reach) < std::abs((tried - a).length() - reach)) {
        turn = -turn;
    }
    rotate_global(skeleton, left_forearm_, Basis(normal, turn));
    // The shoulder: point the arm at it.
    wrist = skeleton->get_bone_global_pose(left_wrist_).origin;
    const Vector3 from = (wrist - a).normalized();
    const Vector3 to = (target - a).normalized();
    if (from.cross(to).length() > 1e-6) {
        rotate_global(skeleton, left_arm_, Basis(Quaternion(from, to)));
    }
    set_global(skeleton, left_wrist_, Transform3D(hand, skeleton->get_bone_global_pose(left_wrist_).origin));
}

// Closes a hand's fingers toward its hold point: each finger's two joints turn
// the same way, about the axis that brings the finger toward the hold point.
void SwbfoBoneAimer::curl(Skeleton3D* skeleton, bool right, int hold, double amount) {
    if (amount <= 0.0 || hold < 0) {
        return;
    }
    const int side = right ? 0 : 1;
    const Vector3 palm = skeleton->get_bone_global_pose(hold).origin;
    const PackedInt32Array& knuckles = finger_knuckles_[side];
    const PackedInt32Array& middles = finger_middles_[side];
    const PackedFloat64Array& scales = finger_scales_[side];
    for (int64_t i = 0; i < knuckles.size(); ++i) {
        const int knuckle = knuckles[i];
        const int middle = middles[i];
        const Vector3 base = skeleton->get_bone_global_pose(knuckle).origin;
        const Vector3 along = skeleton->get_bone_global_pose(middle).origin - base;
        Vector3 axis = along.cross(palm - base);
        if (axis.length() < 1e-6) {
            continue;
        }
        axis = axis.normalized();
        const double bend = scales[i] * amount;
        rotate_global(skeleton, knuckle, Basis(axis, KNUCKLE_CURL * bend));
        rotate_global(skeleton, middle, Basis(axis, MIDDLE_CURL * bend));
    }
}

void SwbfoBoneAimer::_bind_methods() {
    ClassDB::bind_method(D_METHOD("view_rise", "look_pitch"), &SwbfoBoneAimer::view_rise);
    ClassDB::bind_method(D_METHOD("add_finger", "right", "knuckle", "middle", "curl_scale"),
                         &SwbfoBoneAimer::add_finger);
    ClassDB::bind_method(D_METHOD("clear_fingers"), &SwbfoBoneAimer::clear_fingers);

#define SWBFO_AIMER_PROP(type, name)                                                                     \
    ClassDB::bind_method(D_METHOD("set_" #name, "value"), &SwbfoBoneAimer::set_##name);                \
    ClassDB::bind_method(D_METHOD("get_" #name), &SwbfoBoneAimer::get_##name);                         \
    ADD_PROPERTY(PropertyInfo(Variant::type, #name), "set_" #name, "get_" #name);

    SWBFO_AIMER_PROP(FLOAT, pitch)
    SWBFO_AIMER_PROP(FLOAT, leg_yaw)
    SWBFO_AIMER_PROP(BOOL, first_person)
    SWBFO_AIMER_PROP(FLOAT, step)
    SWBFO_AIMER_PROP(TRANSFORM3D, arms)
    SWBFO_AIMER_PROP(VECTOR3, eye_local)
    SWBFO_AIMER_PROP(FLOAT, eye_rise)
    SWBFO_AIMER_PROP(FLOAT, look_down_lean)
    SWBFO_AIMER_PROP(FLOAT, melee_swing)
    SWBFO_AIMER_PROP(BOOL, melee_block)
    SWBFO_AIMER_PROP(BOOL, two_handed)
    SWBFO_AIMER_PROP(FLOAT, place)
    SWBFO_AIMER_PROP(FLOAT, right_curl)
    SWBFO_AIMER_PROP(FLOAT, left_curl)
    SWBFO_AIMER_PROP(PACKED_INT32_ARRAY, spine)
    SWBFO_AIMER_PROP(PACKED_INT32_ARRAY, clavicles)
    SWBFO_AIMER_PROP(INT, left_arm)
    SWBFO_AIMER_PROP(INT, left_forearm)
    SWBFO_AIMER_PROP(INT, left_wrist)
    SWBFO_AIMER_PROP(INT, right_arm)
    SWBFO_AIMER_PROP(INT, right_forearm)
    SWBFO_AIMER_PROP(INT, hold_left)
    SWBFO_AIMER_PROP(INT, hold_right)
    SWBFO_AIMER_PROP(INT, root_bone)
    SWBFO_AIMER_PROP(INT, head_bone)
#undef SWBFO_AIMER_PROP

    // null or a Vector3.
    ClassDB::bind_method(D_METHOD("set_grip", "value"), &SwbfoBoneAimer::set_grip);
    ClassDB::bind_method(D_METHOD("get_grip"), &SwbfoBoneAimer::get_grip);
    ADD_PROPERTY(PropertyInfo(Variant::NIL, "grip", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT),
                 "set_grip", "get_grip");
    ClassDB::bind_method(D_METHOD("set_palm_left", "value"), &SwbfoBoneAimer::set_palm_left);
    ClassDB::bind_method(D_METHOD("get_palm_left"), &SwbfoBoneAimer::get_palm_left);
    ADD_PROPERTY(PropertyInfo(Variant::NIL, "palm_left", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_DEFAULT | PROPERTY_USAGE_NIL_IS_VARIANT),
                 "set_palm_left", "get_palm_left");
}

// --- SwbfoNoiseSynth ----------------------------------------------------

double SwbfoNoiseSynth::next_unit() {
    // xorshift64*: plenty for noise.
    state_ ^= state_ >> 12;
    state_ ^= state_ << 25;
    state_ ^= state_ >> 27;
    return double((state_ * 2685821657736338717ULL) >> 11) * (1.0 / 9007199254740992.0);
}

double SwbfoNoiseSynth::fill(const Ref<AudioStreamGeneratorPlayback>& playback, bool rain, double gust,
                             double rumble) {
    if (playback.is_null()) {
        return rumble;
    }
    const int32_t frames = playback->get_frames_available();
    if (frames <= 0) {
        return rumble;
    }
    PackedVector2Array out;
    out.resize(frames);
    Vector2* w = out.ptrw();
    const double body = rain ? 0.55 : 0.25;
    const double fade = 1.0 / (22050.0 * 3.5);
    for (int32_t i = 0; i < frames; ++i) {
        const double white = next_unit() * 2.0 - 1.0;
        // One-pole low-passes: [0] the hiss's body, [1] the wind's rush, [2] thunder.
        noise_[0] += (white - noise_[0]) * body;
        noise_[1] += (white - noise_[1]) * 0.02;
        noise_[2] += (white - noise_[2]) * 0.004;
        double sample = 0.0;
        if (rain) {
            sample = noise_[0] * 0.6 + noise_[1] * 0.8;
            if (next_unit() < 0.0015) {
                sample += next_unit() - 0.5; // a drop on something near
            }
        } else {
            sample = noise_[1] * 2.2 * gust + noise_[0] * 0.08;
        }
        if (rumble > 0.0) {
            sample += noise_[2] * 14.0 * rumble;
            rumble = std::max(0.0, rumble - fade);
        }
        sample = std::clamp(sample, -1.0, 1.0);
        w[i] = Vector2(real_t(sample), real_t(sample));
    }
    playback->push_buffer(out);
    return rumble;
}

void SwbfoNoiseSynth::_bind_methods() {
    ClassDB::bind_method(D_METHOD("fill", "playback", "rain", "gust", "rumble"), &SwbfoNoiseSynth::fill);
    ClassDB::bind_method(D_METHOD("set_seed", "seed"), &SwbfoNoiseSynth::set_seed);
}

} // namespace swbfo::godot_bindings
