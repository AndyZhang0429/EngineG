#ifndef OBJECT_PROPERTIES_SKELETON_HPP
#define OBJECT_PROPERTIES_SKELETON_HPP

#include "Transform.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// One bone of a mesh's skeleton forest. Bones are stored parent-first, so
// parent is always smaller than the bone's own index (or -1 for a root).
struct Bone {
    std::string name;
    int32_t parent = -1;
    // Local TRS in the bind pose.
    Transform bindPose;
    // Column-major: model-space bind pose -> bone-local space.
    std::array<float, 16> inverseBind{};
};

// One vertex/bone weight. A vertex may have any number of influences; see
// Mesh::influenceOffsets for the per-vertex CSR ranges.
struct VertexInfluence {
    uint32_t bone = 0;
    float weight = 0.0f;
};

enum class AnimationPath : uint8_t {
    Translation,
    Rotation,
    Scale
};

enum class AnimationInterpolation : uint8_t {
    Step,
    Linear
};

struct AnimationChannel {
    uint32_t bone = 0;
    AnimationPath path = AnimationPath::Translation;
    AnimationInterpolation interpolation = AnimationInterpolation::Linear;
    // Seconds, strictly increasing, at least one key.
    std::vector<float> times;
    // Same size as times. Translation/scale use xyz; rotation is xyzw.
    std::vector<Vec4> values;
};

struct AnimationClip {
    std::string name;
    // Largest last-key time over all channels.
    float duration = 0.0f;
    // At most one channel per (bone, path); missing paths keep the bind local.
    std::vector<AnimationChannel> channels;
};

struct Skeleton {
    // Parent-first topological order; multiple roots (parent == -1) are allowed.
    std::vector<Bone> bones;
    // Optional identity root bone used by vertices without valid weights.
    // It is never targeted by animation channels. -1 means unused.
    int32_t restBone = -1;
};

#endif
