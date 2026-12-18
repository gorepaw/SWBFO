#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "common/math.h"
#include "swg/animation_clip.h"
#include "swg/skeleton.h"

namespace swbfo::swg {

// A Galaxies keyframe animation (.ans): KFAT 0003 (rotations as floats) or
// CKAT 0001 (rotations compressed into 32 bits). Per joint, by name: its
// rotation keys (one, if it holds still) and its translation's keys per
// axis, all in SWG space.
//
// Worked out from the files (see the .cpp): a joint's rotation takes the
// place of its bind rotation, between its skeleton's pre- and
// post-multiply rotations; translations are offsets from its bind
// translation (a humanoid's all zero but the root's).
struct KeyframeAnimation {
    struct Track {
        std::string joint;
        std::vector<std::pair<int, Quat>> rotation;                    // (frame, rotation), by frame
        std::array<std::vector<std::pair<int, float>>, 3> translation;  // per axis
    };
    float fps = 30;
    int frames = 0;
    std::vector<Track> tracks;
};

// Throws std::runtime_error on unsupported or malformed data.
KeyframeAnimation parse_keyframe_animation(std::span<const uint8_t> bytes);

// A CKAT compressed rotation: three format bytes (x, y, z) and a 32-bit code.
Quat decompress_rotation(const std::array<uint8_t, 3>& format, uint32_t code);

// Samples an animation for a skeleton at its own frame rate: each joint's
// local rotation (post * key * pre; the bind rotation where the animation
// has no track for it) and the root's translation; and every joint's, where
// it moves another joint too (AnimationClip::translations).
//
// `from_bind`: a key turns the joint from its bind rotation instead
// (post * key * bind * pre). An astromech's clips need it: its tool arms
// lie folded in its body in its bind pose, and its clips hold them at
// identity, which in bind's place would leave them sticking out.
AnimationClip sample_animation(const KeyframeAnimation& animation, const Skeleton& skeleton, const std::string& name,
                               bool from_bind = false);

} // namespace swbfo::swg
