#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "bf2/animation.h"
#include "swg/animation_clip.h"
#include "swg/skeleton.h"

namespace swbfo::retarget {

// One Galaxies joint driven by one Battlefront bone. The aim joints define
// each bone's direction in its rest pose (from the joint toward the aim
// joint); rest poses are aligned by rotating those directions onto each
// other. Without aim joints, the nearest mapped ancestor's alignment is used.
struct BoneMapping {
    std::string swg_joint;
    std::string bf2_bone;
    std::string swg_aim;
    std::string bf2_aim;
};

// Galaxies humanoid skeleton (all_b.skt) <- Battlefront human skeleton.
std::vector<BoneMapping> humanoid_mapping();

// The mapping for a Galaxies skeleton: the humanoid one, or the Jawa's,
// Ewok's, Geonosian's, battle droid's or protocol droid's (their own joint
// names; the Geonosian's legs bend twice, the upper knee taking the calf; the
// droids have one spine joint and no clavicles, the protocol droid no toes),
// whichever's joints it has.
// Throws std::runtime_error if none fits.
std::vector<BoneMapping> mapping_for(const swg::Skeleton& skeleton);

// Retargets a Battlefront animation onto a Galaxies skeleton.
//
// For each mapped joint, the Battlefront bone's world-space rotation away from
// its rest pose is applied to the Galaxies joint's rest pose, after aligning
// the two rest poses' bone directions. The weapon joint ("hold_r") copies the
// world rotation of Battlefront's weapon hardpoint ("hp_weapons"). Other
// unmapped joints (twist bones, fingers, face) keep their rest pose relative
// to their parent. Root motion
// is removed (the clip plays in place); the hip's vertical motion is kept,
// scaled by the ratio of hip heights.
//
// Battlefront's data is mirrored in X relative to Galaxies (verified from the
// rest pose: its right hand is at -X, Galaxies' at +X, both facing +Z), so the
// source is mirrored first. Throws std::runtime_error if a mapped joint or
// bone is missing.
swg::AnimationClip retarget_animation(const swg::Skeleton& target, const bf2::AnimationSkeleton& source_skeleton,
                                      const bf2::Animation& animation, const std::vector<BoneMapping>& mapping,
                                      std::string name);

// The other way: retargets a Galaxies clip onto a Battlefront skeleton (a
// bodysuit's own, its model's rest pose), as Battlefront's local bone
// rotations at Battlefront's 30 frames a second, named name_hash(clip.name).
//
// Each mapped Battlefront bone takes its Galaxies joint's world-space
// rotation away from rest, after aligning the rest poses' bone directions
// (Galaxies' rest pose onto Battlefront's). The weapon hardpoint
// ("hp_weapons") copies the world rotation of Galaxies' "hold_r", so what the
// hand holds (an instrument) sits as it does in a Galaxies hand. Other bones
// get no track (they keep their rest pose relative to their parent). The
// hips ("bone_root") move as Galaxies' root does from its rest, scaled by
// the ratio of hip heights. Throws std::runtime_error if a mapped joint or
// bone is missing (a droid's skeleton without a clavicle).
bf2::Animation retarget_to_battlefront(const bf2::AnimationSkeleton& target, const swg::Skeleton& source_skeleton,
                                       const swg::AnimationClip& clip, const std::vector<BoneMapping>& mapping);

// A Galaxies clip from one Galaxies skeleton onto another (the human's
// dances onto the battle droid's), joints paired by the Battlefront bone
// their mapping_for mappings drive them with, aligned and with the hips
// moving as retarget_to_battlefront's; at the clip's own frames. A target
// joint the source hasn't (or that isn't mapped) keeps its rest pose
// relative to its parent; "hold_r" copies the source's. Throws
// std::runtime_error if no mapping fits either skeleton.
swg::AnimationClip retarget_galaxies(const swg::Skeleton& target, const swg::Skeleton& source_skeleton,
                                     const swg::AnimationClip& clip);

// One Battlefront body's bone driven by another Battlefront skeleton's (General
// Grievous's by the human's): as BoneMapping, both skeletons Battlefront's.
// Without aims, the nearest mapped ancestor's alignment (none at the top).
struct BodyMapping {
    std::string source;
    std::string target;
    std::string source_aim;
    std::string target_aim;
};

// Battlefront's human skeleton onto General Grievous's (cis_inf_generalgrevious):
// he has no neck and one spine bone (bone_abdomen) under his ribcage, and four
// arms: a shoulder each side (bone_r_shoulder) carrying a front arm and a back
// one. The human's clavicles drive his shoulders, its arms his front arms
// (bone_rf_*, bone_lf_*); his back arms aren't driven. His hips, spine and
// head have no aims: both stand upright, so their turns carry over as they
// are (aimed, his head, a long way up and forward of his ribcage, tipped back).
std::vector<BodyMapping> grievous_mapping();

// Galaxies' humanoid skeleton onto General Grievous's (for
// retarget_to_battlefront): as grievous_mapping, Galaxies' spine1 on his
// bone_abdomen, its spine3 on his ribcage, its neck left out.
std::vector<BoneMapping> grievous_galaxies_mapping();

// A Battlefront clip from one Battlefront skeleton (`source`, its bank's) onto
// another of other proportions and bone frames (`target`, a body's own): as
// retarget_to_battlefront, each mapped bone takes its source bone's
// world-space turn away from rest, after aligning the rest poses' bone
// directions; the hips ("bone_root") move as the source's do from rest, scaled
// by the ratio of hip heights; the weapon hardpoint ("hp_weapons", if both
// have one) copies the source's world-space turn. A bone the mapping leaves out
// is never moved by a source bone's motion: it keeps its rest turn on its
// parent, or `hold`'s first frame's (a clip of the target's own: Grievous's
// back arms as his own idle holds them). Rotation tracks for every bone but
// the root; a translation track for the hips only. `frames`: the clip
// stretched to that many frames first (0: its own). Throws
// std::runtime_error if a mapped bone is missing.
bf2::Animation retarget_body(const bf2::AnimationSkeleton& target, const bf2::AnimationSkeleton& source,
                             const bf2::Animation& clip, const std::vector<BodyMapping>& mapping, uint32_t frames = 0,
                             const bf2::Animation* hold = nullptr);

// Where a body without a weapon hardpoint holds one (Grievous: his saber
// hangs on his hand bone): "hp_weapons" under the target bone that the
// source's hardpoint's parent drives, turned and offset from it as the source
// holds it when the target is posed as the source stands at rest.
bf2::AnimationJoint weapon_point(const bf2::AnimationSkeleton& target, const bf2::AnimationSkeleton& source,
                                 const std::vector<BodyMapping>& mapping);

// `base` (a clip on `skeleton`) with `bones` turned as `over` (on the same
// skeleton, at base's frames) turns them in the body's frame, whatever `base`
// does with their parents: a body's own legs and trunk with another clip's
// arms. Tracks: base's, and the bones'.
bf2::Animation overlay_bones(const bf2::AnimationSkeleton& skeleton, const bf2::Animation& base,
                             const bf2::Animation& over, const std::set<uint32_t>& bones);

// `clip`'s bones without a track given `hold`'s first frame's turn (as a
// rotation track over the clip): a body's own pose for the bones a retarget
// leaves out.
void hold_untracked(const bf2::AnimationSkeleton& skeleton, bf2::Animation& clip, const bf2::Animation& hold);

// A clip stretched to `frames` frames, one cycle onto one (turns blended,
// translations interpolated).
bf2::Animation resampled(const bf2::Animation& clip, uint32_t frames);

// The humanoid skeleton's names for a skeleton's mapped joints (those whose
// name differs: the battle droid's "larm" is "lArm"), paired by the
// Battlefront bone that drives both: the game finds a body's head, spine and
// arms by the humanoid's names.
std::map<std::string, std::string> humanoid_joint_names(const swg::Skeleton& skeleton);

} // namespace swbfo::retarget
