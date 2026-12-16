#include "AnimationRuntime.hpp"

#include "../objects/BasicObject.hpp"
#include "../objects/properties/Mesh.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {


glm::dquat normalizedQuat(const Vec4& value){
    glm::dquat result(value.w, value.x, value.y, value.z);
    const double length = glm::length(result);

    if(!(length > 1.0e-12) || !std::isfinite(length)){
        return glm::dquat(1.0, 0.0, 0.0, 0.0);
    }

    return result / length;
}

glm::dquat normalizedQuat(const glm::dquat& value){
    const double length = glm::length(value);

    if(!(length > 1.0e-12) || !std::isfinite(length)){
        return glm::dquat(1.0, 0.0, 0.0, 0.0);
    }

    return value / length;
}

glm::dquat slerpShortest(glm::dquat from, glm::dquat to, double amount){
    from = normalizedQuat(from);
    to = normalizedQuat(to);

    double dot = glm::dot(from, to);

    if(dot < 0.0){
        to = -to;
        dot = -dot;
    }

    dot = std::clamp(dot, -1.0, 1.0);
    amount = std::clamp(amount, 0.0, 1.0);

    if(dot > 0.9995){
        return normalizedQuat(from + (to - from) * amount);
    }

    const double theta = std::acos(dot);
    const double sinTheta = std::sin(theta);
    const double fromWeight = std::sin((1.0 - amount) * theta) / sinTheta;
    const double toWeight = std::sin(amount * theta) / sinTheta;
    return normalizedQuat(from * fromWeight + to * toWeight);
}

Vec4 sampleChannel(const AnimationChannel& channel, double time){
    const size_t keyCount = channel.times.size();

    if(keyCount == 0 || channel.values.size() < keyCount){
        return Vec4{0.0, 0.0, 0.0, 1.0};
    }

    const double firstTime = static_cast<double>(channel.times.front());
    const double lastTime = static_cast<double>(channel.times.back());
    const double clampedTime = std::clamp(time, firstTime, lastTime);

    if(clampedTime <= firstTime){
        Vec4 value = channel.values.front();

        if(channel.path == AnimationPath::Rotation){
            const glm::dquat q = normalizedQuat(value);
            value = {q.x, q.y, q.z, q.w};
        }

        return value;
    }

    if(clampedTime >= lastTime){
        Vec4 value = channel.values[keyCount - 1];

        if(channel.path == AnimationPath::Rotation){
            const glm::dquat q = normalizedQuat(value);
            value = {q.x, q.y, q.z, q.w};
        }

        return value;
    }

    const auto upper = std::upper_bound(
        channel.times.begin(),
        channel.times.end(),
        clampedTime,
        [](double value, float keyTime){
            return value < static_cast<double>(keyTime);
        }
    );

    if(upper == channel.times.begin() || upper == channel.times.end()){
        Vec4 value = upper == channel.times.begin()
            ? channel.values.front()
            : channel.values[keyCount - 1];

        if(channel.path == AnimationPath::Rotation){
            const glm::dquat q = normalizedQuat(value);
            value = {q.x, q.y, q.z, q.w};
        }

        return value;
    }

    const size_t nextIndex = static_cast<size_t>(upper - channel.times.begin());
    const size_t index = nextIndex - 1;
    const double time0 = channel.times[index];
    const double time1 = channel.times[nextIndex];
    const double span = time1 - time0;
    const double amount = span > 0.0 ? (clampedTime - time0) / span : 0.0;
    const Vec4 value0 = channel.values[index];
    const Vec4 value1 = channel.values[nextIndex];

    if(channel.interpolation == AnimationInterpolation::Step){
        if(channel.path == AnimationPath::Rotation){
            const glm::dquat q = normalizedQuat(value0);
            return {q.x, q.y, q.z, q.w};
        }

        return value0;
    }

    if(channel.path == AnimationPath::Rotation){
        const glm::dquat q = slerpShortest(
            normalizedQuat(value0),
            normalizedQuat(value1),
            amount
        );
        return {q.x, q.y, q.z, q.w};
    }

    return {
        value0.x + (value1.x - value0.x) * amount,
        value0.y + (value1.y - value0.y) * amount,
        value0.z + (value1.z - value0.z) * amount,
        1.0
    };
}

glm::dmat4 composeTRS(const glm::dvec3& translation, const glm::dquat& rotation, const glm::dvec3& scale){
    glm::dmat4 result(1.0);
    result = glm::translate(result, translation);
    result = result * glm::mat4_cast(normalizedQuat(rotation));
    result = glm::scale(result, scale);
    return result;
}

glm::dmat4 inverseBindMatrix(const Bone& bone){
    glm::dmat4 result(1.0);

    for(int column = 0; column < 4; ++column){
        for(int row = 0; row < 4; ++row){
            result[column][row] = static_cast<double>(bone.inverseBind[
                static_cast<size_t>(column) * 4 + static_cast<size_t>(row)
            ]);
        }
    }

    return result;
}

std::vector<glm::mat4> evaluatePose(
    const Skeleton& skeleton,
    const AnimationClip* clip,
    double time
){
    const size_t boneCount = skeleton.bones.size();
    std::vector<glm::dvec3> localTranslation(boneCount);
    std::vector<glm::dvec3> localScale(boneCount);
    std::vector<glm::dquat> localRotation(boneCount);

    for(size_t index = 0; index < boneCount; ++index){
        const Transform& bind = skeleton.bones[index].bindPose;
        localTranslation[index] = {bind.translate.x, bind.translate.y, bind.translate.z};
        localRotation[index] = normalizedQuat(bind.rotate);
        localScale[index] = {bind.scale.x, bind.scale.y, bind.scale.z};
    }


    if(clip != nullptr){
        for(const AnimationChannel& channel : clip->channels){
            if(channel.bone >= boneCount){
                continue;
            }

            const Vec4 sampled = sampleChannel(channel, time);

            switch(channel.path){
                case AnimationPath::Translation:
                    localTranslation[channel.bone] = {sampled.x, sampled.y, sampled.z};
                    break;
                case AnimationPath::Rotation:
                    localRotation[channel.bone] = normalizedQuat(sampled);
                    break;
                case AnimationPath::Scale:
                    localScale[channel.bone] = {sampled.x, sampled.y, sampled.z};
                    break;
            }
        }
    }

    std::vector<glm::dmat4> world(boneCount, glm::dmat4(1.0));
    std::vector<glm::mat4> palette(boneCount, glm::mat4(1.0f));

    for(size_t index = 0; index < boneCount; ++index){
        const Bone& bone = skeleton.bones[index];
        const glm::dmat4 local = composeTRS(
            localTranslation[index],
            localRotation[index],
            localScale[index]
        );

        if(bone.parent >= 0 && static_cast<size_t>(bone.parent) < index){
            world[index] = world[static_cast<size_t>(bone.parent)] * local;
        }else{
            world[index] = local;
        }

        if(static_cast<int32_t>(index) == skeleton.restBone){
            palette[index] = glm::mat4(1.0f);
        }else{
            palette[index] = glm::mat4(world[index] * inverseBindMatrix(bone));
        }
    }

    return palette;
}

std::size_t findClipIndex(const Mesh& mesh, const std::string& name){
    for(size_t index = 0; index < mesh.clips.size(); ++index){
        if(mesh.clips[index].name == name){
            return index;
        }
    }

    return static_cast<size_t>(-1);
}

} // namespace

std::vector<glm::mat4> AnimationRuntime::restPalette(const Skeleton& skeleton){
    return evaluatePose(skeleton, nullptr, 0.0);
}

const std::vector<glm::mat4>* AnimationRuntime::findPalette(
    const AnimatorProp* animator,
    const Mesh* mesh,
    uint64_t revision
) const{
    if(animator == nullptr || mesh == nullptr){
        return nullptr;
    }

    const auto found = states_.find(animator);

    if(found == states_.end() || found->second.mesh != mesh || found->second.revision != revision){
        return nullptr;
    }

    if(found->second.palette.empty()){
        return nullptr;
    }

    return &found->second.palette;
}

AnimationRuntime::State& AnimationRuntime::stateFor(const AnimatorProp* animator){
    State& state = states_[animator];
    state.animator = animator;
    return state;
}

void AnimationRuntime::switchClip(State& state, AnimatorProp& animator, const Mesh& mesh){
    state.clipIndex = -1;
    state.warnedMissingClip = false;
    animator.duration_ = 0.0;
    animator.time_ = 0.0;
    animator.finished_ = false;
    animator.playing_ = false;
    animator.stopped_ = true;

    if(!mesh.skeleton.has_value()){
        if(!state.warnedNoData){
            std::fprintf(
                stderr,
                "[engine] animator has no skeletal data on mesh '%s'; using rest pose\n",
                mesh.sourcePath.c_str()
            );
            state.warnedNoData = true;
        }

        return;
    }

    if(animator.clip.empty()){
        return;
    }

    const size_t clipIndex = findClipIndex(mesh, animator.clip);

    if(clipIndex >= mesh.clips.size()){
        if(!state.warnedMissingClip){
            std::fprintf(
                stderr,
                "[engine] animation clip '%s' was not found on mesh '%s'; using rest pose\n",
                animator.clip.c_str(),
                mesh.sourcePath.c_str()
            );
            state.warnedMissingClip = true;
        }

        return;
    }

    state.clipIndex = static_cast<int>(clipIndex);
    animator.duration_ = mesh.clips[clipIndex].duration;
    animator.playing_ = animator.autoplay;
    animator.stopped_ = !animator.autoplay;

    if(animator.playing_ && animator.speed < 0.0f && !animator.loop && animator.duration_ > 0.0){
        animator.time_ = animator.duration_;
    }
}

void AnimationRuntime::bindState(State& state, AnimatorProp& animator, const Mesh& mesh){
    state = State{};
    state.animator = &animator;
    state.mesh = &mesh;
    state.revision = mesh.revision;
    state.observedClip = animator.clip;
    switchClip(state, animator, mesh);
}

void AnimationRuntime::applyCommand(State& state, AnimatorProp& animator){
    const AnimatorProp::Command command = animator.command_;
    animator.command_ = AnimatorProp::Command::None;

    if(state.clipIndex < 0){
        if(command == AnimatorProp::Command::Stop){
            animator.time_ = 0.0;
            animator.playing_ = false;
            animator.finished_ = false;
            animator.stopped_ = true;
        }

        return;
    }

    switch(command){
        case AnimatorProp::Command::None:
            break;
        case AnimatorProp::Command::Play:
            if(animator.stopped_ || animator.finished_){
                animator.time_ = (animator.speed < 0.0f && !animator.loop)
                    ? animator.duration_
                    : 0.0;
                animator.finished_ = false;
                animator.stopped_ = false;
            }

            animator.playing_ = true;
            break;
        case AnimatorProp::Command::Pause:
            animator.playing_ = false;

            if(!animator.finished_){
                animator.stopped_ = false;
            }
            break;
        case AnimatorProp::Command::Stop:
            animator.playing_ = false;
            animator.finished_ = false;
            animator.stopped_ = true;
            animator.time_ = 0.0;
            break;
    }
}

void AnimationRuntime::advance(State& state, AnimatorProp& animator, double deltaSeconds){
    (void)state;

    if(animator.loop){
        animator.finished_ = false;
    }

    if(!animator.playing_ || animator.duration_ <= 0.0 || animator.speed == 0.0f){
        if(animator.playing_ && animator.duration_ <= 0.0 && !animator.loop){
            animator.playing_ = false;
            animator.finished_ = true;
            animator.stopped_ = false;
        }

        return;
    }

    const double step = deltaSeconds * static_cast<double>(animator.speed);

    if(animator.loop){
        double next = std::fmod(animator.time_ + step, animator.duration_);

        if(next < 0.0){
            next += animator.duration_;
        }

        animator.time_ = next;
        animator.finished_ = false;
        return;
    }

    const double next = animator.time_ + step;

    if(animator.speed > 0.0f){
        if(next >= animator.duration_){
            animator.time_ = animator.duration_;
            animator.playing_ = false;
            animator.finished_ = true;
            animator.stopped_ = false;
        }else{
            animator.time_ = next;
        }
    }else if(animator.speed < 0.0f){
        if(next <= 0.0){
            animator.time_ = 0.0;
            animator.playing_ = false;
            animator.finished_ = true;
            animator.stopped_ = false;
        }else{
            animator.time_ = next;
        }
    }
}

void AnimationRuntime::step(AnimatorProp& animator, const Mesh* mesh, double deltaSeconds){
    State& state = stateFor(&animator);

    if(mesh == nullptr){
        return;
    }

    const bool rebound = state.mesh != mesh || state.revision != mesh->revision;

    if(rebound){
        bindState(state, animator, *mesh);
    }else if(animator.clip != state.observedClip){
        state.observedClip = animator.clip;
        switchClip(state, animator, *mesh);
    }

    applyCommand(state, animator);

    if(animator.seekPending_){
        animator.seekPending_ = false;

        if(state.clipIndex >= 0){
            animator.time_ = std::clamp(
                animator.seekTime_,
                0.0,
                static_cast<double>(animator.duration_)
            );
            animator.finished_ = false;
            animator.stopped_ = false;
        }else{
            animator.time_ = 0.0;
        }

        animator.seekTime_ = 0.0;
    }


    if(deltaSeconds < 0.0){
        deltaSeconds = 0.0;
    }

    advance(state, animator, deltaSeconds);

    if(!mesh->skeleton.has_value()){
        state.palette.clear();
        return;
    }

    const AnimationClip* clip = state.clipIndex >= 0 && static_cast<size_t>(state.clipIndex) < mesh->clips.size()
        ? &mesh->clips[static_cast<size_t>(state.clipIndex)]
        : nullptr;
    state.palette = evaluatePose(*mesh->skeleton, clip, animator.time_);
}

void AnimationRuntime::stepObject(BasicObject* object, double deltaSeconds){
    if(object == nullptr){
        return;
    }

    AnimatorProp* animator = dynamic_cast<AnimatorProp*>(object);

    if(animator == nullptr){
        return;
    }

    MeshProp* meshProp = dynamic_cast<MeshProp*>(object);

    if(meshProp == nullptr){
        if(warnedNoMesh_.insert(animator).second){
            std::fprintf(stderr, "[engine] AnimatorProp requires a MeshProp; animation skipped\n");
        }

        return;
    }

    warnedNoMesh_.erase(animator);
    step(*animator, &meshProp->mesh, deltaSeconds);
}
