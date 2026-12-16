#include "ArmSwingBehavior.hpp"

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/AnimatorProp.hpp>
#include <engine/objects/properties/Mesh.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <cstdio>
#include <utility>

void ArmSwingBehavior::onInit(){
    if(owner() == nullptr){
        return;
    }

    MeshProp* meshProp = dynamic_cast<MeshProp*>(owner());
    AnimatorProp* animator = dynamic_cast<AnimatorProp*>(owner());

    if(meshProp == nullptr || animator == nullptr){
        std::fprintf(stderr, "[ArmSwingBehavior] requires MeshProp and AnimatorProp on the same object\n");
        return;
    }

    Mesh& mesh = meshProp->mesh;

    if(!mesh.skeleton.has_value()){
        return;
    }

    if(onlyWhenNoClip && !mesh.clips.empty()){
        return;
    }

    if(!(duration > 0.0) || !std::isfinite(duration)){
        std::fprintf(stderr, "[ArmSwingBehavior] duration must be positive\n");
        return;
    }

    const glm::vec3 rotationAxis(
        static_cast<float>(axis.x),
        static_cast<float>(axis.y),
        static_cast<float>(axis.z)
    );

    if(glm::dot(rotationAxis, rotationAxis) <= 1.0e-12f){
        std::fprintf(stderr, "[ArmSwingBehavior] rotation axis must not be zero\n");
        return;
    }

    int32_t boneIndex = -1;

    for(size_t index = 0; index < mesh.skeleton->bones.size(); ++index){
        if(mesh.skeleton->bones[index].name == boneName){
            boneIndex = static_cast<int32_t>(index);
            break;
        }
    }

    if(boneIndex < 0){
        std::fprintf(
            stderr,
            "[ArmSwingBehavior] bone '%s' was not found; behavior skipped\n",
            boneName.c_str()
        );
        return;
    }

    const glm::quat rotated = glm::angleAxis(
        glm::radians(static_cast<float>(angleDegrees)),
        glm::normalize(rotationAxis)
    );

    AnimationClip clip{};
    clip.name = clipName;
    clip.duration = static_cast<float>(duration);

    AnimationChannel channel{};
    channel.bone = static_cast<uint32_t>(boneIndex);
    channel.path = AnimationPath::Rotation;
    channel.interpolation = AnimationInterpolation::Linear;
    channel.times = {
        0.0f,
        static_cast<float>(duration * 0.5),
        static_cast<float>(duration)
    };
    channel.values = {
        {0.0, 0.0, 0.0, 1.0},
        {rotated.x, rotated.y, rotated.z, rotated.w},
        {0.0, 0.0, 0.0, 1.0}
    };
    clip.channels.push_back(channel);

    bool replaced = false;

    for(AnimationClip& existing : mesh.clips){
        if(existing.name == clipName){
            existing = std::move(clip);
            replaced = true;
            break;
        }
    }

    if(!replaced){
        mesh.clips.push_back(std::move(clip));
    }

    animator->clip = clipName;
    animator->loop = true;
    animator->autoplay = true;
}
