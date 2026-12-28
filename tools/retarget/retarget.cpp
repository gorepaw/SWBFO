#include "retarget/retarget.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>

#include "bf2/hash.h"

namespace swbfo::retarget {
namespace {

struct Pose {
    std::vector<Quat> rotation;  // world space
    std::vector<Vec3> position;  // world space
};

Pose swg_rest_pose(const swg::Skeleton& skeleton) {
    Pose pose;
    for (const swg::Joint& joint : skeleton.joints) {
        if (joint.parent < 0) {
            pose.rotation.push_back(joint.rotation);
            pose.position.push_back(joint.translation);
        } else {
            const size_t p = size_t(joint.parent);
            pose.rotation.push_back(pose.rotation[p] * joint.rotation);
            pose.position.push_back(pose.position[p] + rotate(pose.rotation[p], joint.translation));
        }
    }
    return pose;
}

// Battlefront's animation data is mirrored in X relative to Galaxies: in the
// human rest pose the right hand is at -X (Galaxies: +X) while both face +Z.
// Mirroring X maps one onto the other (the same operation as to_gltf()).
Vec3 bf2_to_swg(Vec3 v) {
    return to_gltf(v);
}
Quat bf2_to_swg(Quat q) {
    return to_gltf(q);
}

// Battlefront pose at `frame` (rest pose if `animation` is null), in Galaxies
// space. The root joint always uses its rest transform, which removes root motion.
Pose bf2_pose(const bf2::AnimationSkeleton& skeleton, const bf2::Animation* animation, uint32_t frame) {
    Pose pose;
    for (size_t i = 0; i < skeleton.joints.size(); ++i) {
        const bf2::AnimationJoint& joint = skeleton.joints[i];
        Quat local_rotation = joint.rotation;
        Vec3 local_translation = joint.translation;
        const bf2::AnimationTrack* track = animation ? animation->track(joint.hash) : nullptr;
        if (track && joint.parent_hash != 0) {
            local_rotation = track->rotations[frame];
            local_translation = track->translations[frame];
        }
        local_rotation = bf2_to_swg(local_rotation);
        local_translation = bf2_to_swg(local_translation);
        const int parent = joint.parent_hash == 0 ? -1 : skeleton.find(joint.parent_hash);
        if (parent < 0) {
            pose.rotation.push_back(local_rotation);
            pose.position.push_back(local_translation);
        } else {
            pose.rotation.push_back(pose.rotation[size_t(parent)] * local_rotation);
            pose.position.push_back(pose.position[size_t(parent)] + rotate(pose.rotation[size_t(parent)], local_translation));
        }
    }
    return pose;
}

int require_swg(const swg::Skeleton& skeleton, const std::string& name) {
    const int index = skeleton.find(name);
    if (index < 0) {
        throw std::runtime_error("retarget: Galaxies skeleton has no joint '" + name + "'");
    }
    return index;
}

int require_bf2(const bf2::AnimationSkeleton& skeleton, const std::string& name) {
    const int index = skeleton.find(bf2::name_hash(name));
    if (index < 0) {
        throw std::runtime_error("retarget: Battlefront skeleton has no bone '" + name + "'");
    }
    return index;
}

struct ResolvedMapping {
    int bf2_bone = -1;
    Quat alignment;  // rotates the Galaxies rest bone direction onto the Battlefront one
};

} // namespace

std::vector<BoneMapping> humanoid_mapping() {
    return {
        {"root", "bone_root", "spine3", "bone_ribcage"},
        {"spine1", "bone_a_spine", "spine2", "bone_b_spine"},
        {"spine2", "bone_b_spine", "spine3", "bone_ribcage"},
        {"spine3", "bone_ribcage", "neck", "bone_neck"},
        {"neck", "bone_neck", "Head", "bone_head"},
        {"Head", "bone_head", "", ""},
        {"lClav", "bone_l_clavicle", "lArm", "bone_l_upperarm"},
        {"lArm", "bone_l_upperarm", "lForeArm", "bone_l_forearm"},
        {"lForeArm", "bone_l_forearm", "lWrist", "bone_l_hand"},
        {"lWrist", "bone_l_hand", "", ""},
        {"rClav", "bone_r_clavicle", "rArm", "bone_r_upperarm"},
        {"rArm", "bone_r_upperarm", "rForeArm", "bone_r_forearm"},
        {"rForeArm", "bone_r_forearm", "rWrist", "bone_r_hand"},
        {"rWrist", "bone_r_hand", "", ""},
        {"lThigh", "bone_l_thigh", "lShin", "bone_l_calf"},
        {"lShin", "bone_l_calf", "lAnkle", "bone_l_foot"},
        {"lAnkle", "bone_l_foot", "lToe", "bone_l_toe"},
        {"lToe", "bone_l_toe", "", ""},
        {"rThigh", "bone_r_thigh", "rShin", "bone_r_calf"},
        {"rShin", "bone_r_calf", "rAnkle", "bone_r_foot"},
        {"rAnkle", "bone_r_foot", "rToe", "bone_r_toe"},
        {"rToe", "bone_r_toe", "", ""},
    };
}

namespace {

std::vector<BoneMapping> jawa_mapping() {
    return {
        {"root", "bone_root", "spine02", "bone_ribcage"},
        {"spine01", "bone_a_spine", "spine02", "bone_ribcage"},
        {"spine02", "bone_ribcage", "neck", "bone_neck"},
        {"neck", "bone_neck", "head", "bone_head"},
        {"head", "bone_head", "", ""},
        {"l_clavicle", "bone_l_clavicle", "l_arm", "bone_l_upperarm"},
        {"l_arm", "bone_l_upperarm", "l_forearm", "bone_l_forearm"},
        {"l_forearm", "bone_l_forearm", "l_wrist", "bone_l_hand"},
        {"l_wrist", "bone_l_hand", "", ""},
        {"r_clavicle", "bone_r_clavicle", "r_arm", "bone_r_upperarm"},
        {"r_arm", "bone_r_upperarm", "r_forearm", "bone_r_forearm"},
        {"r_forearm", "bone_r_forearm", "r_wrist", "bone_r_hand"},
        {"r_wrist", "bone_r_hand", "", ""},
        {"l_thigh", "bone_l_thigh", "l_shin", "bone_l_calf"},
        {"l_shin", "bone_l_calf", "l_foot", "bone_l_foot"},
        {"l_foot", "bone_l_foot", "l_toe", "bone_l_toe"},
        {"l_toe", "bone_l_toe", "", ""},
        {"r_thigh", "bone_r_thigh", "r_shin", "bone_r_calf"},
        {"r_shin", "bone_r_calf", "r_foot", "bone_r_foot"},
        {"r_foot", "bone_r_foot", "r_toe", "bone_r_toe"},
        {"r_toe", "bone_r_toe", "", ""},
    };
}

std::vector<BoneMapping> ewok_mapping() {
    return {
        {"root", "bone_root", "spine2_joint", "bone_ribcage"},
        {"spine1_joint", "bone_a_spine", "spine2_joint", "bone_ribcage"},
        {"spine2_joint", "bone_ribcage", "neck", "bone_neck"},
        {"neck", "bone_neck", "head", "bone_head"},
        {"head", "bone_head", "", ""},
        {"l_clav", "bone_l_clavicle", "l_shoulder", "bone_l_upperarm"},
        {"l_shoulder", "bone_l_upperarm", "l_elbow", "bone_l_forearm"},
        {"l_elbow", "bone_l_forearm", "l_wrist", "bone_l_hand"},
        {"l_wrist", "bone_l_hand", "", ""},
        {"r_clav", "bone_r_clavicle", "r_shoulder", "bone_r_upperarm"},
        {"r_shoulder", "bone_r_upperarm", "r_elbow", "bone_r_forearm"},
        {"r_elbow", "bone_r_forearm", "r_wrist", "bone_r_hand"},
        {"r_wrist", "bone_r_hand", "", ""},
        {"l_thigh", "bone_l_thigh", "l_knee", "bone_l_calf"},
        {"l_knee", "bone_l_calf", "l_ankle", "bone_l_foot"},
        {"l_ankle", "bone_l_foot", "l_toes", "bone_l_toe"},
        {"l_toes", "bone_l_toe", "", ""},
        {"r_thigh", "bone_r_thigh", "r_knee", "bone_r_calf"},
        {"r_knee", "bone_r_calf", "r_ankle", "bone_r_foot"},
        {"r_ankle", "bone_r_foot", "r_toes", "bone_r_toe"},
        {"r_toes", "bone_r_toe", "", ""},
    };
}

std::vector<BoneMapping> geonosian_mapping() {
    return {
        {"root", "bone_root", "spine2", "bone_ribcage"},
        {"spine1", "bone_a_spine", "spine2", "bone_ribcage"},
        {"spine2", "bone_ribcage", "neck", "bone_neck"},
        {"neck", "bone_neck", "head", "bone_head"},
        {"head", "bone_head", "", ""},
        {"L_Shoulder", "bone_l_upperarm", "L_Elbow", "bone_l_forearm"},
        {"L_Elbow", "bone_l_forearm", "L_Wrist", "bone_l_hand"},
        {"L_Wrist", "bone_l_hand", "", ""},
        {"R_Shoulder", "bone_r_upperarm", "R_Elbow", "bone_r_forearm"},
        {"R_Elbow", "bone_r_forearm", "R_Wrist", "bone_r_hand"},
        {"R_Wrist", "bone_r_hand", "", ""},
        {"l_hip", "bone_l_thigh", "L_Knee_1", "bone_l_calf"},
        {"L_Knee_1", "bone_l_calf", "L_ankle", "bone_l_foot"},
        {"L_ankle", "bone_l_foot", "LF_Toe", "bone_l_toe"},
        {"r_hip", "bone_r_thigh", "R_Knee_1", "bone_r_calf"},
        {"R_Knee_1", "bone_r_calf", "R_ankle", "bone_r_foot"},
        {"R_ankle", "bone_r_foot", "RF_Toe", "bone_r_toe"},
    };
}

// Galaxies' B1 battle droid (appearance/battle_droid.sat): one spine joint
// (it takes the ribcage, which carries the lower spine's bend), no
// clavicles, and an ulna (a twist joint) between forearm and wrist.
std::vector<BoneMapping> battle_droid_mapping() {
    return {
        {"root", "bone_root", "spine", "bone_ribcage"},
        {"spine", "bone_ribcage", "neck", "bone_neck"},
        {"neck", "bone_neck", "head", "bone_head"},
        {"head", "bone_head", "", ""},
        {"larm", "bone_l_upperarm", "lforearm", "bone_l_forearm"},
        {"lforearm", "bone_l_forearm", "lwrist", "bone_l_hand"},
        {"lwrist", "bone_l_hand", "", ""},
        {"rarm", "bone_r_upperarm", "rforearm", "bone_r_forearm"},
        {"rforearm", "bone_r_forearm", "rwrist", "bone_r_hand"},
        {"rwrist", "bone_r_hand", "", ""},
        {"lthigh", "bone_l_thigh", "lknee", "bone_l_calf"},
        {"lknee", "bone_l_calf", "lankle", "bone_l_foot"},
        {"lankle", "bone_l_foot", "ltoe", "bone_l_toe"},
        {"ltoe", "bone_l_toe", "", ""},
        {"rthigh", "bone_r_thigh", "rknee", "bone_r_calf"},
        {"rknee", "bone_r_calf", "rankle", "bone_r_foot"},
        {"rankle", "bone_r_foot", "rtoe", "bone_r_toe"},
        {"rtoe", "bone_r_toe", "", ""},
    };
}

// Galaxies' protocol droid (appearance/c3po.sat's protocol_droid.skt, C-3PO's
// and every 3PO's): one spine joint as the battle droid's, no clavicles, its
// left upper arm named "larm5", and no toes (each foot keeps its shin's
// alignment).
std::vector<BoneMapping> protocol_droid_mapping() {
    return {
        {"root", "bone_root", "spine", "bone_ribcage"},
        {"spine", "bone_ribcage", "neck", "bone_neck"},
        {"neck", "bone_neck", "head", "bone_head"},
        {"head", "bone_head", "", ""},
        {"larm5", "bone_l_upperarm", "lForearm", "bone_l_forearm"},
        {"lForearm", "bone_l_forearm", "lWrist", "bone_l_hand"},
        {"lWrist", "bone_l_hand", "", ""},
        {"rArm", "bone_r_upperarm", "rForearm", "bone_r_forearm"},
        {"rForearm", "bone_r_forearm", "rWrist", "bone_r_hand"},
        {"rWrist", "bone_r_hand", "", ""},
        {"lThigh", "bone_l_thigh", "lShin", "bone_l_calf"},
        {"lShin", "bone_l_calf", "lFoot", "bone_l_foot"},
        {"lFoot", "bone_l_foot", "", ""},
        {"rThigh", "bone_r_thigh", "rShin", "bone_r_calf"},
        {"rShin", "bone_r_calf", "rFoot", "bone_r_foot"},
        {"rFoot", "bone_r_foot", "", ""},
    };
}

} // namespace

std::vector<BoneMapping> mapping_for(const swg::Skeleton& skeleton) {
    for (auto make : {humanoid_mapping, jawa_mapping, ewok_mapping, geonosian_mapping, battle_droid_mapping,
                      protocol_droid_mapping}) {
        std::vector<BoneMapping> mapping = make();
        const bool fits = std::all_of(mapping.begin(), mapping.end(), [&](const BoneMapping& m) {
            return skeleton.find(m.swg_joint) >= 0 && (m.swg_aim.empty() || skeleton.find(m.swg_aim) >= 0);
        });
        if (fits) {
            return mapping;
        }
    }
    throw std::runtime_error("retarget: no bone mapping fits this Galaxies skeleton");
}

swg::AnimationClip retarget_animation(const swg::Skeleton& target, const bf2::AnimationSkeleton& source_skeleton,
                                      const bf2::Animation& animation, const std::vector<BoneMapping>& mapping,
                                      std::string name) {
    const Pose swg_rest = swg_rest_pose(target);
    const Pose bf2_rest = bf2_pose(source_skeleton, nullptr, 0);

    // Resolve the mapping, computing each joint's rest alignment.
    std::vector<std::optional<ResolvedMapping>> resolved(target.joints.size());
    for (const BoneMapping& m : mapping) {
        const int j = require_swg(target, m.swg_joint);
        ResolvedMapping r;
        r.bf2_bone = require_bf2(source_skeleton, m.bf2_bone);
        if (!m.swg_aim.empty()) {
            const int swg_aim = require_swg(target, m.swg_aim);
            const int bf2_aim = require_bf2(source_skeleton, m.bf2_aim);
            const Vec3 swg_direction = normalized(swg_rest.position[size_t(swg_aim)] - swg_rest.position[size_t(j)]);
            const Vec3 bf2_direction =
                normalized(bf2_rest.position[size_t(bf2_aim)] - bf2_rest.position[size_t(r.bf2_bone)]);
            r.alignment = rotation_between(swg_direction, bf2_direction);
        } else {
            for (int a = target.joints[size_t(j)].parent; a >= 0; a = target.joints[size_t(a)].parent) {
                if (resolved[size_t(a)]) {
                    r.alignment = resolved[size_t(a)]->alignment;
                    break;
                }
            }
        }
        resolved[size_t(j)] = r;
    }

    // The weapon joint copies Battlefront's weapon hardpoint orientation in
    // world space, so guns are held the way Battlefront holds them. Both
    // games' weapon models point +Z with +Y up (Galaxies E-11: muzzle at
    // z = 0.305, scope at y = 0.104), so no extra correction is applied.
    const int swg_weapon = target.find("hold_r");
    const int bf2_weapon = source_skeleton.find(bf2::name_hash("hp_weapons"));

    // Hip height ratio for the vertical root motion.
    // The joint the mapping drives with Battlefront's left thigh.
    std::string swg_thigh = "lThigh";
    for (const BoneMapping& m : mapping) {
        if (m.bf2_bone == "bone_l_thigh") {
            swg_thigh = m.swg_joint;
        }
    }
    const int swg_hip = require_swg(target, swg_thigh);
    const int bf2_hip = require_bf2(source_skeleton, "bone_l_thigh");
    const int bf2_root = require_bf2(source_skeleton, "bone_root");
    const float hip_scale = bf2_rest.position[size_t(bf2_hip)].y != 0
                                ? swg_rest.position[size_t(swg_hip)].y / bf2_rest.position[size_t(bf2_hip)].y
                                : 1.0f;

    swg::AnimationClip clip;
    clip.name = std::move(name);
    clip.fps = bf2::animation_fps;
    for (uint32_t frame = 0; frame < animation.frame_count; ++frame) {
        const Pose source = bf2_pose(source_skeleton, &animation, frame);
        std::vector<Quat> world(target.joints.size());
        std::vector<Quat> local(target.joints.size());
        for (size_t j = 0; j < target.joints.size(); ++j) {
            const int parent = target.joints[j].parent;
            const Quat parent_world = parent < 0 ? Quat{} : world[size_t(parent)];
            if (resolved[j]) {
                const size_t b = size_t(resolved[j]->bf2_bone);
                const Quat delta = source.rotation[b] * conjugate(bf2_rest.rotation[b]);
                world[j] = normalized(delta * resolved[j]->alignment * swg_rest.rotation[j]);
            } else if (int(j) == swg_weapon && bf2_weapon >= 0) {
                world[j] = source.rotation[size_t(bf2_weapon)];
            } else {
                world[j] = parent_world * target.joints[j].rotation;
            }
            local[j] = normalized(conjugate(parent_world) * world[j]);
        }
        clip.rotations.push_back(std::move(local));

        const float lift = (source.position[size_t(bf2_root)].y - bf2_rest.position[size_t(bf2_root)].y) * hip_scale;
        clip.root_translations.push_back(target.joints[0].translation + Vec3{0, lift, 0});
    }
    return clip;
}

namespace {

// A Galaxies clip's pose at (fractional) frame `at`, world space: its frames'
// local rotations and root translation blended, the rest of each joint's
// translation its bind one.
Pose swg_pose(const swg::Skeleton& skeleton, const swg::AnimationClip& clip, float at) {
    const size_t frames = clip.rotations.size();
    const size_t a = std::min(size_t(at), frames - 1);
    const size_t b = std::min(a + 1, frames - 1);
    const float s = at - float(a);
    Pose pose;
    for (size_t j = 0; j < skeleton.joints.size(); ++j) {
        const swg::Joint& joint = skeleton.joints[j];
        const Quat p = clip.rotations[a][j];
        Quat q = clip.rotations[b][j];
        if (p.w * q.w + p.x * q.x + p.y * q.y + p.z * q.z < 0) {
            q = {-q.w, -q.x, -q.y, -q.z};
        }
        const Quat local = normalized(Quat{p.w + (q.w - p.w) * s, p.x + (q.x - p.x) * s, p.y + (q.y - p.y) * s,
                                           p.z + (q.z - p.z) * s});
        Vec3 translation = joint.translation;
        if (j == 0 && !clip.root_translations.empty()) {
            const Vec3 ta = clip.root_translations[std::min(a, clip.root_translations.size() - 1)];
            const Vec3 tb = clip.root_translations[std::min(b, clip.root_translations.size() - 1)];
            translation = Vec3{ta.x + (tb.x - ta.x) * s, ta.y + (tb.y - ta.y) * s, ta.z + (tb.z - ta.z) * s};
        }
        if (joint.parent < 0) {
            pose.rotation.push_back(local);
            pose.position.push_back(translation);
        } else {
            const size_t parent = size_t(joint.parent);
            pose.rotation.push_back(pose.rotation[parent] * local);
            pose.position.push_back(pose.position[parent] + rotate(pose.rotation[parent], translation));
        }
    }
    return pose;
}

} // namespace

bf2::Animation retarget_to_battlefront(const bf2::AnimationSkeleton& target, const swg::Skeleton& source_skeleton,
                                       const swg::AnimationClip& clip, const std::vector<BoneMapping>& mapping) {
    if (clip.rotations.empty()) {
        throw std::runtime_error("retarget: clip " + clip.name + " has no frames");
    }
    const Pose swg_rest = swg_rest_pose(source_skeleton);
    const Pose bf2_rest = bf2_pose(target, nullptr, 0);
    const size_t bones = target.joints.size();
    std::vector<int> parents(bones);
    for (size_t i = 0; i < bones; ++i) {
        parents[i] = target.joints[i].parent_hash == 0 ? -1 : target.find(target.joints[i].parent_hash);
    }

    // Each mapped bone's Galaxies joint, and the alignment rotating
    // Battlefront's rest bone direction onto Galaxies'.
    struct Source {
        int swg_joint = -1;
        Quat alignment;
    };
    std::vector<std::optional<Source>> resolved(bones);
    for (const BoneMapping& m : mapping) {
        const int b = require_bf2(target, m.bf2_bone);
        Source r;
        r.swg_joint = require_swg(source_skeleton, m.swg_joint);
        if (!m.swg_aim.empty()) {
            const int swg_aim = require_swg(source_skeleton, m.swg_aim);
            const int bf2_aim = require_bf2(target, m.bf2_aim);
            const Vec3 swg_direction =
                normalized(swg_rest.position[size_t(swg_aim)] - swg_rest.position[size_t(r.swg_joint)]);
            const Vec3 bf2_direction = normalized(bf2_rest.position[size_t(bf2_aim)] - bf2_rest.position[size_t(b)]);
            r.alignment = rotation_between(bf2_direction, swg_direction);
        }
        resolved[size_t(b)] = r;
    }
    // Without aim bones, the nearest mapped ancestor's alignment (the
    // mapping lists parents before their children, so theirs are final).
    for (const BoneMapping& m : mapping) {
        if (!m.swg_aim.empty()) {
            continue;
        }
        const int b = require_bf2(target, m.bf2_bone);
        for (int a = parents[size_t(b)]; a >= 0; a = parents[size_t(a)]) {
            if (resolved[size_t(a)]) {
                resolved[size_t(b)]->alignment = resolved[size_t(a)]->alignment;
                break;
            }
        }
    }

    const int swg_weapon = source_skeleton.find("hold_r");
    const int bf2_weapon = swg_weapon >= 0 ? target.find(bf2::name_hash("hp_weapons")) : -1;
    const int bf2_root = require_bf2(target, "bone_root");
    std::string swg_thigh = "lThigh";
    std::string swg_root_name = "root";
    for (const BoneMapping& m : mapping) {
        if (m.bf2_bone == "bone_l_thigh") swg_thigh = m.swg_joint;
        if (m.bf2_bone == "bone_root") swg_root_name = m.swg_joint;
    }
    const int swg_root = require_swg(source_skeleton, swg_root_name);
    const int swg_hip = require_swg(source_skeleton, swg_thigh);
    const int bf2_hip = require_bf2(target, "bone_l_thigh");
    const float hip_scale = swg_rest.position[size_t(swg_hip)].y != 0
                                ? bf2_rest.position[size_t(bf2_hip)].y / swg_rest.position[size_t(swg_hip)].y
                                : 1.0f;

    // Battlefront's 30 frames a second, over the clip's length.
    const size_t source_frames = clip.rotations.size();
    const float duration = float(source_frames - 1) / (clip.fps > 0 ? clip.fps : bf2::animation_fps);
    const uint32_t frames = std::max<uint32_t>(1, uint32_t(std::lround(duration * bf2::animation_fps)) + 1);

    bf2::Animation out;
    out.name_hash = bf2::name_hash(clip.name);
    out.frame_count = frames;
    std::vector<int> track_of(bones, -1);
    for (size_t i = 0; i < bones; ++i) {
        if (resolved[i] || int(i) == bf2_weapon) {
            track_of[i] = int(out.tracks.size());
            out.tracks.push_back({target.joints[i].hash, {}, {}});
        }
    }

    for (uint32_t frame = 0; frame < frames; ++frame) {
        const float at = frames < 2 ? 0.0f : float(frame) * float(source_frames - 1) / float(frames - 1);
        const Pose source = swg_pose(source_skeleton, clip, at);
        std::vector<Quat> world(bones);
        std::vector<Vec3> position(bones);
        for (size_t i = 0; i < bones; ++i) {
            const bf2::AnimationJoint& joint = target.joints[i];
            const int parent = parents[i];
            const Quat parent_world = parent < 0 ? Quat{} : world[size_t(parent)];
            const Vec3 parent_position = parent < 0 ? Vec3{} : position[size_t(parent)];
            Vec3 local_translation = bf2_to_swg(joint.translation);
            if (resolved[i]) {
                const size_t j = size_t(resolved[i]->swg_joint);
                const Quat delta = source.rotation[j] * conjugate(swg_rest.rotation[j]);
                world[i] = normalized(delta * resolved[i]->alignment * bf2_rest.rotation[i]);
            } else if (int(i) == bf2_weapon) {
                world[i] = source.rotation[size_t(swg_weapon)];
            } else {
                world[i] = normalized(parent_world * bf2_to_swg(joint.rotation));
            }
            if (int(i) == bf2_root) {
                const Vec3 moved = source.position[size_t(swg_root)] - swg_rest.position[size_t(swg_root)];
                const Vec3 wanted =
                    bf2_rest.position[i] + Vec3{moved.x * hip_scale, moved.y * hip_scale, moved.z * hip_scale};
                local_translation = rotate(conjugate(parent_world), wanted - parent_position);
            }
            position[i] = parent_position + rotate(parent_world, local_translation);
            if (track_of[i] >= 0) {
                bf2::AnimationTrack& track = out.tracks[size_t(track_of[i])];
                // Back into Battlefront's space (mirroring X is its own inverse).
                track.rotations.push_back(bf2_to_swg(normalized(conjugate(parent_world) * world[i])));
                if (int(i) == bf2_root) {
                    track.translations.push_back(bf2_to_swg(local_translation));
                }
            }
        }
    }
    return out;
}

namespace {

// A skeleton's mapped joint driven by Battlefront's `bf2_bone`, or "".
std::string joint_for_bone(const std::vector<BoneMapping>& mapping, const std::string& bf2_bone) {
    for (const BoneMapping& m : mapping) {
        if (m.bf2_bone == bf2_bone) {
            return m.swg_joint;
        }
    }
    return "";
}

} // namespace

std::map<std::string, std::string> humanoid_joint_names(const swg::Skeleton& skeleton) {
    std::map<std::string, std::string> names;
    const std::vector<BoneMapping> human = humanoid_mapping();
    for (const BoneMapping& m : mapping_for(skeleton)) {
        if (const std::string to = joint_for_bone(human, m.bf2_bone); !to.empty() && to != m.swg_joint) {
            names[m.swg_joint] = to;
        }
    }
    return names;
}

swg::AnimationClip retarget_galaxies(const swg::Skeleton& target, const swg::Skeleton& source_skeleton,
                                     const swg::AnimationClip& clip) {
    if (clip.rotations.empty()) {
        throw std::runtime_error("retarget: clip " + clip.name + " has no frames");
    }
    const std::vector<BoneMapping> target_mapping = mapping_for(target);
    const std::vector<BoneMapping> source_mapping = mapping_for(source_skeleton);
    const Pose target_rest = swg_rest_pose(target);
    const Pose source_rest = swg_rest_pose(source_skeleton);

    // Each target joint's source joint: the one Battlefront's same bone
    // drives, aligned by their aim joints' rest directions (else the nearest
    // mapped ancestor's alignment, as retarget_animation does).
    struct Source {
        int joint = -1;
        Quat alignment;
    };
    std::vector<std::optional<Source>> resolved(target.joints.size());
    for (const BoneMapping& m : target_mapping) {
        const std::string from = joint_for_bone(source_mapping, m.bf2_bone);
        if (from.empty()) {
            continue;  // (a clavicle the target hasn't)
        }
        const int j = require_swg(target, m.swg_joint);
        Source r;
        r.joint = require_swg(source_skeleton, from);
        const std::string from_aim = m.bf2_aim.empty() ? "" : joint_for_bone(source_mapping, m.bf2_aim);
        if (!m.swg_aim.empty() && !from_aim.empty()) {
            const int target_aim = require_swg(target, m.swg_aim);
            const int source_aim = require_swg(source_skeleton, from_aim);
            const Vec3 target_direction =
                normalized(target_rest.position[size_t(target_aim)] - target_rest.position[size_t(j)]);
            const Vec3 source_direction =
                normalized(source_rest.position[size_t(source_aim)] - source_rest.position[size_t(r.joint)]);
            r.alignment = rotation_between(target_direction, source_direction);
        } else {
            for (int a = target.joints[size_t(j)].parent; a >= 0; a = target.joints[size_t(a)].parent) {
                if (resolved[size_t(a)]) {
                    r.alignment = resolved[size_t(a)]->alignment;
                    break;
                }
            }
        }
        resolved[size_t(j)] = r;
    }

    // What the hand holds sits as in the source's hand; the hips move as the
    // source's root does from its rest, scaled by the ratio of hip heights.
    const int target_weapon = target.find("hold_r");
    const int source_weapon = source_skeleton.find("hold_r");
    const int source_root = require_swg(source_skeleton, joint_for_bone(source_mapping, "bone_root"));
    const int target_hip = require_swg(target, joint_for_bone(target_mapping, "bone_l_thigh"));
    const int source_hip = require_swg(source_skeleton, joint_for_bone(source_mapping, "bone_l_thigh"));
    const float hip_scale = source_rest.position[size_t(source_hip)].y != 0
                                ? target_rest.position[size_t(target_hip)].y / source_rest.position[size_t(source_hip)].y
                                : 1.0f;

    swg::AnimationClip out;
    out.name = clip.name;
    out.fps = clip.fps;
    for (size_t frame = 0; frame < clip.rotations.size(); ++frame) {
        const Pose source = swg_pose(source_skeleton, clip, float(frame));
        std::vector<Quat> world(target.joints.size());
        std::vector<Quat> local(target.joints.size());
        for (size_t j = 0; j < target.joints.size(); ++j) {
            const int parent = target.joints[j].parent;
            const Quat parent_world = parent < 0 ? Quat{} : world[size_t(parent)];
            if (resolved[j]) {
                const size_t s = size_t(resolved[j]->joint);
                const Quat delta = source.rotation[s] * conjugate(source_rest.rotation[s]);
                world[j] = normalized(delta * resolved[j]->alignment * target_rest.rotation[j]);
            } else if (int(j) == target_weapon && source_weapon >= 0) {
                world[j] = source.rotation[size_t(source_weapon)];
            } else {
                world[j] = parent_world * target.joints[j].rotation;
            }
            local[j] = normalized(conjugate(parent_world) * world[j]);
        }
        out.rotations.push_back(std::move(local));
        const Vec3 moved = source.position[size_t(source_root)] - source_rest.position[size_t(source_root)];
        out.root_translations.push_back(target.joints[0].translation +
                                        Vec3{moved.x * hip_scale, moved.y * hip_scale, moved.z * hip_scale});
    }
    return out;
}

std::vector<BodyMapping> grievous_mapping() {
    return {
        {"bone_root", "bone_root", "", ""},
        {"bone_pelvis", "bone_pelvis", "", ""},
        {"bone_a_spine", "bone_abdomen", "", ""},
        {"bone_ribcage", "bone_ribcage", "", ""},
        {"bone_head", "bone_head", "", ""},
        {"bone_l_clavicle", "bone_l_shoulder", "bone_l_upperarm", "bone_lf_upperarm"},
        {"bone_l_upperarm", "bone_lf_upperarm", "bone_l_forearm", "bone_lf_forearm"},
        {"bone_l_forearm", "bone_lf_forearm", "bone_l_hand", "bone_lf_wrist"},
        {"bone_l_hand", "bone_lf_hand", "", ""},
        {"bone_r_clavicle", "bone_r_shoulder", "bone_r_upperarm", "bone_rf_upperarm"},
        {"bone_r_upperarm", "bone_rf_upperarm", "bone_r_forearm", "bone_rf_forearm"},
        {"bone_r_forearm", "bone_rf_forearm", "bone_r_hand", "bone_rf_wrist"},
        {"bone_r_hand", "bone_rf_hand", "", ""},
        {"bone_l_thigh", "bone_l_thigh", "bone_l_calf", "bone_l_calf"},
        {"bone_l_calf", "bone_l_calf", "bone_l_foot", "bone_l_foot"},
        {"bone_l_foot", "bone_l_foot", "bone_l_toe", "bone_l_toe"},
        {"bone_l_toe", "bone_l_toe", "", ""},
        {"bone_r_thigh", "bone_r_thigh", "bone_r_calf", "bone_r_calf"},
        {"bone_r_calf", "bone_r_calf", "bone_r_foot", "bone_r_foot"},
        {"bone_r_foot", "bone_r_foot", "bone_r_toe", "bone_r_toe"},
        {"bone_r_toe", "bone_r_toe", "", ""},
    };
}

std::vector<BoneMapping> grievous_galaxies_mapping() {
    return {
        {"root", "bone_root", "", ""},
        {"spine1", "bone_abdomen", "", ""},
        {"spine3", "bone_ribcage", "", ""},
        {"Head", "bone_head", "", ""},
        {"lClav", "bone_l_shoulder", "lArm", "bone_lf_upperarm"},
        {"lArm", "bone_lf_upperarm", "lForeArm", "bone_lf_forearm"},
        {"lForeArm", "bone_lf_forearm", "lWrist", "bone_lf_wrist"},
        {"lWrist", "bone_lf_hand", "", ""},
        {"rClav", "bone_r_shoulder", "rArm", "bone_rf_upperarm"},
        {"rArm", "bone_rf_upperarm", "rForeArm", "bone_rf_forearm"},
        {"rForeArm", "bone_rf_forearm", "rWrist", "bone_rf_wrist"},
        {"rWrist", "bone_rf_hand", "", ""},
        {"lThigh", "bone_l_thigh", "lShin", "bone_l_calf"},
        {"lShin", "bone_l_calf", "lAnkle", "bone_l_foot"},
        {"lAnkle", "bone_l_foot", "lToe", "bone_l_toe"},
        {"lToe", "bone_l_toe", "", ""},
        {"rThigh", "bone_r_thigh", "rShin", "bone_r_calf"},
        {"rShin", "bone_r_calf", "rAnkle", "bone_r_foot"},
        {"rAnkle", "bone_r_foot", "rToe", "bone_r_toe"},
        {"rToe", "bone_r_toe", "", ""},
    };
}

namespace {

std::vector<int> body_parents(const bf2::AnimationSkeleton& skeleton) {
    std::vector<int> parents(skeleton.joints.size());
    for (size_t i = 0; i < skeleton.joints.size(); ++i) {
        parents[i] = skeleton.joints[i].parent_hash == 0 ? -1 : skeleton.find(skeleton.joints[i].parent_hash);
    }
    return parents;
}

// A Battlefront skeleton's pose at `frame` of `clip` (its rest pose without
// one), world space, in Battlefront's own (no mirroring: both skeletons are
// Battlefront's). The root keeps its rest transform (no root motion).
Pose body_pose(const bf2::AnimationSkeleton& skeleton, const std::vector<int>& parents, const bf2::Animation* clip,
               uint32_t frame) {
    Pose pose;
    for (size_t i = 0; i < skeleton.joints.size(); ++i) {
        const bf2::AnimationJoint& joint = skeleton.joints[i];
        Quat rotation = joint.rotation;
        Vec3 translation = joint.translation;
        const bf2::AnimationTrack* track = clip != nullptr && parents[i] >= 0 ? clip->track(joint.hash) : nullptr;
        if (track != nullptr && !track->rotations.empty()) {
            rotation = track->rotations[std::min<size_t>(frame, track->rotations.size() - 1)];
        }
        if (track != nullptr && !track->translations.empty()) {
            translation = track->translations[std::min<size_t>(frame, track->translations.size() - 1)];
        }
        if (parents[i] < 0) {
            pose.rotation.push_back(rotation);
            pose.position.push_back(translation);
        } else {
            const size_t p = size_t(parents[i]);
            pose.rotation.push_back(normalized(pose.rotation[p] * rotation));
            pose.position.push_back(pose.position[p] + rotate(pose.rotation[p], translation));
        }
    }
    return pose;
}

int require_body(const bf2::AnimationSkeleton& skeleton, const std::string& name, const char* which) {
    const int index = skeleton.find(bf2::name_hash(name));
    if (index < 0) {
        throw std::runtime_error(std::string("retarget: ") + which + " skeleton has no bone '" + name + "'");
    }
    return index;
}

struct BodySource {
    int bone = -1;
    Quat alignment;  // turns the target's rest bone direction onto the source's
};

// Each target bone's source bone and alignment (parents' alignments first:
// the skeleton lists parents before children).
std::vector<std::optional<BodySource>> resolve_body(const bf2::AnimationSkeleton& target,
                                                    const bf2::AnimationSkeleton& source,
                                                    const std::vector<BodyMapping>& mapping, const Pose& target_rest,
                                                    const Pose& source_rest, const std::vector<int>& parents) {
    std::vector<std::optional<BodySource>> resolved(target.joints.size());
    std::vector<bool> aimed(target.joints.size(), false);
    for (const BodyMapping& m : mapping) {
        const int t = require_body(target, m.target, "target");
        BodySource r;
        r.bone = require_body(source, m.source, "source");
        if (!m.source_aim.empty()) {
            const int ta = require_body(target, m.target_aim, "target");
            const int sa = require_body(source, m.source_aim, "source");
            r.alignment = rotation_between(normalized(target_rest.position[size_t(ta)] - target_rest.position[size_t(t)]),
                                           normalized(source_rest.position[size_t(sa)] - source_rest.position[size_t(r.bone)]));
            aimed[size_t(t)] = true;
        }
        resolved[size_t(t)] = r;
    }
    for (size_t t = 0; t < resolved.size(); ++t) {
        if (!resolved[t] || aimed[t]) {
            continue;
        }
        for (int a = parents[t]; a >= 0; a = parents[size_t(a)]) {
            if (resolved[size_t(a)]) {
                resolved[t]->alignment = resolved[size_t(a)]->alignment;
                break;
            }
        }
    }
    return resolved;
}

Quat blend(Quat p, Quat q, float s) {
    if (p.w * q.w + p.x * q.x + p.y * q.y + p.z * q.z < 0) {
        q = {-q.w, -q.x, -q.y, -q.z};
    }
    return normalized(Quat{p.w + (q.w - p.w) * s, p.x + (q.x - p.x) * s, p.y + (q.y - p.y) * s, p.z + (q.z - p.z) * s});
}

} // namespace

bf2::Animation resampled(const bf2::Animation& clip, uint32_t frames) {
    if (frames == 0 || frames == clip.frame_count || clip.frame_count == 0) {
        return clip;
    }
    bf2::Animation out{clip.name_hash, frames, {}};
    for (const bf2::AnimationTrack& from : clip.tracks) {
        bf2::AnimationTrack track{from.bone_hash, {}, {}};
        for (uint32_t f = 0; f < frames; ++f) {
            const float at = frames < 2 ? 0.0f : float(f) * float(clip.frame_count - 1) / float(frames - 1);
            const uint32_t a = std::min(uint32_t(at), clip.frame_count - 1);
            const uint32_t b = std::min(a + 1, clip.frame_count - 1);
            const float s = at - float(a);
            if (!from.rotations.empty()) {
                track.rotations.push_back(blend(from.rotations[std::min<size_t>(a, from.rotations.size() - 1)],
                                                from.rotations[std::min<size_t>(b, from.rotations.size() - 1)], s));
            }
            if (!from.translations.empty()) {
                const Vec3 p = from.translations[std::min<size_t>(a, from.translations.size() - 1)];
                const Vec3 q = from.translations[std::min<size_t>(b, from.translations.size() - 1)];
                track.translations.push_back(p + (q - p) * s);
            }
        }
        out.tracks.push_back(std::move(track));
    }
    return out;
}

bf2::Animation retarget_body(const bf2::AnimationSkeleton& target, const bf2::AnimationSkeleton& source,
                             const bf2::Animation& clip, const std::vector<BodyMapping>& mapping, uint32_t frames,
                             const bf2::Animation* hold) {
    if (clip.frame_count == 0) {
        throw std::runtime_error("retarget: clip has no frames");
    }
    const bf2::Animation from = resampled(clip, frames);
    const std::vector<int> target_parents = body_parents(target);
    const std::vector<int> source_parents = body_parents(source);
    const Pose target_rest = body_pose(target, target_parents, nullptr, 0);
    const Pose source_rest = body_pose(source, source_parents, nullptr, 0);
    const std::vector<std::optional<BodySource>> resolved =
        resolve_body(target, source, mapping, target_rest, source_rest, target_parents);

    const int target_weapon = target.find(bf2::name_hash("hp_weapons"));
    const int source_weapon = source.find(bf2::name_hash("hp_weapons"));
    const int target_root = require_body(target, "bone_root", "target");
    const int source_root = require_body(source, "bone_root", "source");
    const int target_hip = require_body(target, "bone_l_thigh", "target");
    const int source_hip = require_body(source, "bone_l_thigh", "source");
    const float hip_scale = source_rest.position[size_t(source_hip)].y != 0
                                ? target_rest.position[size_t(target_hip)].y / source_rest.position[size_t(source_hip)].y
                                : 1.0f;

    bf2::Animation out{clip.name_hash, from.frame_count, {}};
    std::vector<int> track_of(target.joints.size(), -1);
    for (size_t i = 0; i < target.joints.size(); ++i) {
        if (target_parents[i] >= 0) {
            track_of[i] = int(out.tracks.size());
            out.tracks.push_back({target.joints[i].hash, {}, {}});
        }
    }
    for (uint32_t frame = 0; frame < from.frame_count; ++frame) {
        const Pose posed = body_pose(source, source_parents, &from, frame);
        std::vector<Quat> world(target.joints.size());
        std::vector<Vec3> position(target.joints.size());
        for (size_t i = 0; i < target.joints.size(); ++i) {
            const bf2::AnimationJoint& joint = target.joints[i];
            const int parent = target_parents[i];
            const Quat parent_world = parent < 0 ? Quat{} : world[size_t(parent)];
            const Vec3 parent_position = parent < 0 ? Vec3{} : position[size_t(parent)];
            Vec3 local_translation = joint.translation;
            if (parent < 0) {
                world[i] = joint.rotation;
            } else if (resolved[i]) {
                const size_t s = size_t(resolved[i]->bone);
                const Quat delta = posed.rotation[s] * conjugate(source_rest.rotation[s]);
                world[i] = normalized(delta * resolved[i]->alignment * target_rest.rotation[i]);
            } else if (int(i) == target_weapon && source_weapon >= 0) {
                world[i] = posed.rotation[size_t(source_weapon)];
            } else {
                Quat local = joint.rotation;
                if (const bf2::AnimationTrack* t = hold != nullptr ? hold->track(joint.hash) : nullptr;
                    t != nullptr && !t->rotations.empty()) {
                    local = t->rotations[0];
                }
                world[i] = normalized(parent_world * local);
            }
            if (int(i) == target_root) {
                const Vec3 moved = posed.position[size_t(source_root)] - source_rest.position[size_t(source_root)];
                const Vec3 wanted = target_rest.position[i] + moved * hip_scale;
                local_translation = rotate(conjugate(parent_world), wanted - parent_position);
            }
            position[i] = parent_position + rotate(parent_world, local_translation);
            if (track_of[i] >= 0) {
                bf2::AnimationTrack& track = out.tracks[size_t(track_of[i])];
                track.rotations.push_back(normalized(conjugate(parent_world) * world[i]));
                if (int(i) == target_root) {
                    track.translations.push_back(local_translation);
                }
            }
        }
    }
    return out;
}

bf2::AnimationJoint weapon_point(const bf2::AnimationSkeleton& target, const bf2::AnimationSkeleton& source,
                                 const std::vector<BodyMapping>& mapping) {
    const std::vector<int> target_parents = body_parents(target);
    const std::vector<int> source_parents = body_parents(source);
    const Pose target_rest = body_pose(target, target_parents, nullptr, 0);
    const Pose source_rest = body_pose(source, source_parents, nullptr, 0);
    const std::vector<std::optional<BodySource>> resolved =
        resolve_body(target, source, mapping, target_rest, source_rest, target_parents);
    const int weapon = require_body(source, "hp_weapons", "source");
    const int hand = source_parents[size_t(weapon)];
    for (size_t t = 0; t < resolved.size(); ++t) {
        if (!resolved[t] || resolved[t]->bone != hand) {
            continue;
        }
        // The target's hand as it turns with the source standing at rest.
        const Quat posed_hand = normalized(resolved[t]->alignment * target_rest.rotation[t]);
        const Vec3 offset = source_rest.position[size_t(weapon)] - source_rest.position[size_t(hand)];
        return bf2::AnimationJoint{bf2::name_hash("hp_weapons"), target.joints[t].hash,
                                   normalized(conjugate(posed_hand) * source_rest.rotation[size_t(weapon)]),
                                   rotate(conjugate(posed_hand), offset)};
    }
    throw std::runtime_error("retarget: the mapping drives no target bone with the source's weapon hand");
}

bf2::Animation overlay_bones(const bf2::AnimationSkeleton& skeleton, const bf2::Animation& base,
                             const bf2::Animation& over, const std::set<uint32_t>& bones) {
    const std::vector<int> parents = body_parents(skeleton);
    bf2::Animation out{base.name_hash, base.frame_count, {}};
    std::vector<int> track_of(skeleton.joints.size(), -1);
    for (size_t i = 0; i < skeleton.joints.size(); ++i) {
        const uint32_t hash = skeleton.joints[i].hash;
        if (parents[i] >= 0 && (base.track(hash) != nullptr || bones.contains(hash))) {
            track_of[i] = int(out.tracks.size());
            bf2::AnimationTrack track{hash, {}, {}};
            if (const bf2::AnimationTrack* b = base.track(hash)) {
                track.translations = b->translations;
            }
            out.tracks.push_back(std::move(track));
        }
    }
    const auto local_rotation = [](const bf2::Animation& clip, const bf2::AnimationJoint& joint, uint32_t frame) {
        const bf2::AnimationTrack* t = clip.track(joint.hash);
        return t != nullptr && !t->rotations.empty() ? t->rotations[std::min<size_t>(frame, t->rotations.size() - 1)]
                                                     : joint.rotation;
    };
    for (uint32_t frame = 0; frame < base.frame_count; ++frame) {
        std::vector<Quat> over_world(skeleton.joints.size());
        std::vector<Quat> world(skeleton.joints.size());
        for (size_t i = 0; i < skeleton.joints.size(); ++i) {
            const bf2::AnimationJoint& joint = skeleton.joints[i];
            const int parent = parents[i];
            const Quat over_parent = parent < 0 ? Quat{} : over_world[size_t(parent)];
            const Quat parent_world = parent < 0 ? Quat{} : world[size_t(parent)];
            over_world[i] = parent < 0 ? joint.rotation : normalized(over_parent * local_rotation(over, joint, frame));
            if (parent < 0) {
                world[i] = joint.rotation;
            } else if (bones.contains(joint.hash)) {
                world[i] = over_world[i];
            } else {
                world[i] = normalized(parent_world * local_rotation(base, joint, frame));
            }
            if (track_of[i] >= 0) {
                out.tracks[size_t(track_of[i])].rotations.push_back(normalized(conjugate(parent_world) * world[i]));
            }
        }
    }
    return out;
}

void hold_untracked(const bf2::AnimationSkeleton& skeleton, bf2::Animation& clip, const bf2::Animation& hold) {
    for (const bf2::AnimationJoint& joint : skeleton.joints) {
        if (joint.parent_hash == 0 || clip.track(joint.hash) != nullptr) {
            continue;
        }
        const bf2::AnimationTrack* t = hold.track(joint.hash);
        if (t == nullptr || t->rotations.empty()) {
            continue;
        }
        clip.tracks.push_back({joint.hash, std::vector<Quat>(clip.frame_count, t->rotations[0]), {}});
    }
}

} // namespace swbfo::retarget
