#pragma once

#include <string>
#include <vector>

#include "common/math.h"

namespace swbfo::swg {

// An animation for a Galaxies skeleton, sampled at a fixed rate (SWG space).
struct AnimationClip {
    std::string name;
    float fps = 30.0f;
    std::vector<std::vector<Quat>> rotations;  // [frame][joint]: local rotation
    std::vector<Vec3> root_translations;       // [frame]: local translation of joint 0
    // [frame][joint]: every joint's local translation, where the clip moves
    // more joints than the root (an astromech's tool arms sliding out of its
    // body); empty where only the root moves (a humanoid's clips).
    std::vector<std::vector<Vec3>> translations;
};

} // namespace swbfo::swg
