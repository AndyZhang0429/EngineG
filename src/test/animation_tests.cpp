#include <engine/animation/AnimationRuntime.hpp>
#include <engine/objects/properties/AnimatorProp.hpp>
#include <engine/objects/properties/Mesh.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace {

int failureCount = 0;

void check(bool condition, const char* expression, int line){
    if(!condition){
        std::fprintf(stderr, "animation_tests:%d: check failed: %s\n", line, expression);
        ++failureCount;
    }
}

#define CHECK(expression) check((expression), #expression, __LINE__)

std::array<float, 16> flatten(const glm::mat4& matrix){
    std::array<float, 16> result{};

    for(int column = 0; column < 4; ++column){
        for(int row = 0; row < 4; ++row){
            result[static_cast<size_t>(column) * 4 + static_cast<size_t>(row)] =
                matrix[column][row];
        }
    }

    return result;
}

glm::quat zRotation(float degrees){
    return glm::angleAxis(glm::radians(degrees), glm::vec3(0.0f, 0.0f, 1.0f));
}

glm::mat4 expectedUpperPalette(float degrees){
    return glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f)) *
           glm::mat4_cast(zRotation(degrees)) *
           glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -1.0f, 0.0f));
}

bool approxMat4(const glm::mat4& left, const glm::mat4& right, float epsilon = 1.0e-4f){
    for(int column = 0; column < 4; ++column){
        for(int row = 0; row < 4; ++row){
            if(std::fabs(left[column][row] - right[column][row]) > epsilon){
                return false;
            }
        }
    }

    return true;
}

bool approx(double left, double right, double epsilon = 1.0e-6){
    return std::fabs(left - right) <= epsilon;
}

Vec4 rotationValue(const glm::quat& value){
    return {value.x, value.y, value.z, value.w};
}

AnimationChannel makeRotationChannel(
    uint32_t bone,
    const std::vector<float>& times,
    const std::vector<Vec4>& values
){
    AnimationChannel channel{};
    channel.bone = bone;
    channel.path = AnimationPath::Rotation;
    channel.interpolation = AnimationInterpolation::Linear;
    channel.times = times;
    channel.values = values;
    return channel;
}

Mesh makeChainMesh(){
    Mesh mesh{};
    Skeleton skeleton{};

    Bone root{};
    root.name = "root";
    root.parent = -1;
    root.bindPose = Transform{};
    root.inverseBind = flatten(glm::mat4(1.0f));
    skeleton.bones.push_back(root);

    Bone upper{};
    upper.name = "upper";
    upper.parent = 0;
    upper.bindPose = Transform{};
    upper.bindPose.translate = {0.0, 1.0, 0.0};
    upper.inverseBind = flatten(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -1.0f, 0.0f)));
    skeleton.bones.push_back(upper);
    mesh.skeleton = skeleton;

    AnimationClip rotate{};
    rotate.name = "Rotate";
    rotate.duration = 2.0f;
    rotate.channels.push_back(makeRotationChannel(
        1,
        {0.0f, 2.0f},
        {rotationValue(zRotation(0.0f)), rotationValue(zRotation(120.0f))}
    ));
    mesh.clips.push_back(rotate);

    AnimationClip shortClip{};
    shortClip.name = "Short";
    shortClip.duration = 1.0f;
    shortClip.channels.push_back(makeRotationChannel(
        1,
        {0.0f, 1.0f},
        {rotationValue(zRotation(0.0f)), rotationValue(zRotation(120.0f))}
    ));
    mesh.clips.push_back(shortClip);

    return mesh;
}

constexpr int kExpectedBonesInManyBones = 1101;
constexpr int kExpectedInfluencesPerVertex = 8;

std::filesystem::path testModelPath(const char* name){
    return std::filesystem::path(__FILE__).parent_path() / ".." / ".." /
           "assets" / "models" / "tests" / name;
}

void testRuntimeBasics(){
    Mesh mesh = makeChainMesh();
    AnimationRuntime runtime;

    const std::vector<glm::mat4> rest = AnimationRuntime::restPalette(*mesh.skeleton);
    CHECK(rest.size() == 2);
    CHECK(approxMat4(rest[0], glm::mat4(1.0f)));
    CHECK(approxMat4(rest[1], glm::mat4(1.0f)));

    AnimatorProp animator;
    animator.clip = "Rotate";
    animator.speed = 0.5f;
    animator.loop = true;
    animator.autoplay = true;

    CHECK(runtime.findPalette(&animator, &mesh, 0) == nullptr);
    runtime.step(animator, &mesh, 1.0);
    CHECK(animator.playing());
    CHECK(!animator.finished());
    CHECK(approx(animator.time(), 0.5));
    CHECK(approx(animator.duration(), 2.0));

    const std::vector<glm::mat4>* palette = runtime.findPalette(&animator, &mesh, 0);
    CHECK(palette != nullptr && palette->size() == 2);

    if(palette != nullptr && palette->size() == 2){
        CHECK(approxMat4((*palette)[0], glm::mat4(1.0f)));
        CHECK(approxMat4((*palette)[1], expectedUpperPalette(30.0f)));
    }

    // A revision mismatch must not return the old palette.
    CHECK(runtime.findPalette(&animator, &mesh, 1) == nullptr);
}

void testTransportAndLooping(){
    Mesh mesh = makeChainMesh();
    AnimationRuntime runtime;

    // Reverse looping wraps through zero.
    AnimatorProp reverseLoop;
    reverseLoop.clip = "Rotate";
    reverseLoop.speed = -0.5f;
    reverseLoop.loop = true;
    reverseLoop.autoplay = true;
    runtime.step(reverseLoop, &mesh, 0.5);
    CHECK(approx(reverseLoop.time(), 1.75));
    runtime.step(reverseLoop, &mesh, 4.0);
    CHECK(approx(reverseLoop.time(), 1.75));
    CHECK(reverseLoop.playing() && !reverseLoop.finished());

    // Non-loop reverse starts at the end and finishes at zero.
    AnimatorProp reverseOnce;
    reverseOnce.clip = "Rotate";
    reverseOnce.speed = -1.0f;
    reverseOnce.loop = false;
    reverseOnce.autoplay = true;
    runtime.step(reverseOnce, &mesh, 0.25);
    CHECK(approx(reverseOnce.time(), 1.75));
    CHECK(reverseOnce.playing());
    runtime.step(reverseOnce, &mesh, 3.0);
    CHECK(approx(reverseOnce.time(), 0.0));
    CHECK(!reverseOnce.playing() && reverseOnce.finished());
    reverseOnce.play();
    runtime.step(reverseOnce, &mesh, 0.25);
    CHECK(approx(reverseOnce.time(), 1.75));
    CHECK(reverseOnce.playing() && !reverseOnce.finished());

    // Non-loop forward clamps at the end, then play() restarts.
    AnimatorProp forwardOnce;
    forwardOnce.clip = "Short";
    forwardOnce.speed = 1.0f;
    forwardOnce.loop = false;
    forwardOnce.autoplay = true;
    runtime.step(forwardOnce, &mesh, 1.5);
    CHECK(approx(forwardOnce.time(), 1.0));
    CHECK(approx(forwardOnce.duration(), 1.0));
    CHECK(!forwardOnce.playing() && forwardOnce.finished());
    forwardOnce.play();
    runtime.step(forwardOnce, &mesh, 0.25);
    CHECK(approx(forwardOnce.time(), 0.25));
    CHECK(forwardOnce.playing() && !forwardOnce.finished());

    // Pause, seek, resume, stop.
    AnimatorProp transport;
    transport.clip = "Rotate";
    transport.autoplay = true;
    runtime.step(transport, &mesh, 0.2);
    CHECK(approx(transport.time(), 0.2));
    transport.pause();
    runtime.step(transport, &mesh, 1.0);
    CHECK(!transport.playing());
    CHECK(approx(transport.time(), 0.2));
    transport.seek(1.5);
    runtime.step(transport, &mesh, 0.0);
    CHECK(approx(transport.time(), 1.5));
    transport.play();
    runtime.step(transport, &mesh, 0.25);
    CHECK(transport.playing());
    CHECK(approx(transport.time(), 1.75));
    transport.stop();
    runtime.step(transport, &mesh, 1.0);
    CHECK(approx(transport.time(), 0.0));
    CHECK(!transport.playing() && !transport.finished());
    transport.play();
    runtime.step(transport, &mesh, 0.5);
    CHECK(approx(transport.time(), 0.5));

    // Play + seek in the same step.
    AnimatorProp seekPlay;
    seekPlay.clip = "Rotate";
    seekPlay.autoplay = false;
    seekPlay.loop = false;
    runtime.step(seekPlay, &mesh, 1.0);
    CHECK(!seekPlay.playing() && approx(seekPlay.time(), 0.0));
    seekPlay.play();
    seekPlay.seek(1.9);
    runtime.step(seekPlay, &mesh, 0.0);
    CHECK(seekPlay.playing());
    CHECK(approx(seekPlay.time(), 1.9));

    // A zero-speed clip stays playing without advancing.
    AnimatorProp zeroSpeed;
    zeroSpeed.clip = "Rotate";
    zeroSpeed.speed = 0.0f;
    zeroSpeed.autoplay = true;
    runtime.step(zeroSpeed, &mesh, 1.0);
    CHECK(zeroSpeed.playing());
    CHECK(approx(zeroSpeed.time(), 0.0));
}

void testClipSwitchingAndAutoplay(){
    Mesh mesh = makeChainMesh();
    AnimationRuntime runtime;

    AnimatorProp animator;
    animator.clip = "Short";
    animator.autoplay = true;
    animator.loop = true;
    runtime.step(animator, &mesh, 0.5);
    CHECK(approx(animator.time(), 0.5));
    CHECK(approx(animator.duration(), 1.0));

    // Changing the field switches clips and uses autoplay.
    animator.clip = "Rotate";
    runtime.step(animator, &mesh, 0.25);
    CHECK(approx(animator.duration(), 2.0));
    CHECK(approx(animator.time(), 0.25));
    CHECK(animator.playing());

    // Changing autoplay alone does not pause the current clip.
    animator.autoplay = false;
    runtime.step(animator, &mesh, 0.25);
    CHECK(animator.playing());
    CHECK(approx(animator.time(), 0.5));

    // An empty clip shows the rest pose and stops.
    animator.clip.clear();
    runtime.step(animator, &mesh, 0.25);
    CHECK(!animator.playing());
    CHECK(approx(animator.time(), 0.0));
    CHECK(approx(animator.duration(), 0.0));
    const std::vector<glm::mat4>* palette = runtime.findPalette(&animator, &mesh, 0);
    CHECK(palette != nullptr && palette->size() == 2);

    if(palette != nullptr && palette->size() == 2){
        CHECK(approxMat4((*palette)[1], glm::mat4(1.0f)));
    }

    // Missing clips keep the rest pose and do not throw.
    animator.clip = "DoesNotExist";
    runtime.step(animator, &mesh, 0.25);
    CHECK(!animator.playing());
    CHECK(approx(animator.duration(), 0.0));

    // A valid clip recovers.
    animator.clip = "Short";
    animator.autoplay = true;
    runtime.step(animator, &mesh, 0.5);
    CHECK(animator.playing());
    CHECK(approx(animator.time(), 0.5));
    CHECK(approx(animator.duration(), 1.0));
}

void testSamplingNearClipEnd(){
    Mesh mesh = makeChainMesh();
    AnimationRuntime runtime;
    AnimatorProp animator;
    animator.clip = "Rotate";
    animator.loop = false;
    animator.autoplay = true;
    animator.speed = 1.0f;

    // This time is below the double-precision clip end but rounds up to the
    // last float key. Key lookup must still stay inside the key arrays.
    runtime.step(animator, &mesh, 1.99999999);
    CHECK(!animator.finished());
    CHECK(animator.playing());
    CHECK(animator.time() < 2.0);

    const std::vector<glm::mat4>* palette = runtime.findPalette(&animator, &mesh, 0);
    CHECK(palette != nullptr && palette->size() == 2);

    if(palette != nullptr && palette->size() == 2){
        for(const glm::mat4& matrix : *palette){
            for(int column = 0; column < 4; ++column){
                for(int row = 0; row < 4; ++row){
                    CHECK(std::isfinite(matrix[column][row]));
                }
            }
        }
    }

    runtime.step(animator, &mesh, 0.5);
    CHECK(animator.finished());
    CHECK(approx(animator.time(), 2.0));
}

void testLoaderTwoBones(){
    Mesh mesh;
    mesh.loadModel(testModelPath("bend.gltf").string());

    CHECK(mesh.skeleton.has_value());

    if(!mesh.skeleton.has_value()){
        return;
    }

    CHECK(mesh.clips.size() == 2);
    CHECK(mesh.clips[0].name == "Bend");
    CHECK(mesh.clips[1].name == "Sway");
    CHECK(approx(mesh.clips[0].duration, 2.0, 1.0e-4));
    CHECK(approx(mesh.clips[1].duration, 1.5, 1.0e-4));
    CHECK(mesh.revision == 1);

    size_t maxInfluences = 0;

    for(size_t vertex = 0; vertex < mesh.vertices.size(); ++vertex){
        const uint32_t first = mesh.influenceOffsets[vertex];
        const uint32_t end = mesh.influenceOffsets[vertex + 1];
        CHECK(end >= first);
        maxInfluences = std::max(maxInfluences, static_cast<size_t>(end - first));
        double total = 0.0;

        for(uint32_t index = first; index < end; ++index){
            CHECK(mesh.influences[index].bone < mesh.skeleton->bones.size());
            total += mesh.influences[index].weight;
        }

        CHECK(approx(total, 1.0, 1.0e-4));
    }

    CHECK(maxInfluences == 2);

    AnimationRuntime runtime;
    AnimatorProp animator;
    animator.clip = "Bend";
    animator.loop = false;
    animator.autoplay = true;
    runtime.step(animator, &mesh, 1.0);
    const std::vector<glm::mat4>* palette = runtime.findPalette(&animator, &mesh, mesh.revision);
    CHECK(palette != nullptr && palette->size() == mesh.skeleton->bones.size());
}

void testLoaderNoCaps(){
    Mesh mesh;
    mesh.loadModel(testModelPath("many_bones.gltf").string());

    CHECK(mesh.skeleton.has_value());
    CHECK(mesh.clips.size() == 1);

    if(!mesh.skeleton.has_value()){
        return;
    }

    CHECK(mesh.skeleton->bones.size() == kExpectedBonesInManyBones);
    CHECK(mesh.skeleton->bones.size() > 1024);
    CHECK(mesh.clips[0].name == "Twist");

    size_t verticesWithMoreThanFourInfluences = 0;
    size_t maxInfluences = 0;

    for(size_t vertex = 0; vertex < mesh.vertices.size(); ++vertex){
        const uint32_t first = mesh.influenceOffsets[vertex];
        const uint32_t end = mesh.influenceOffsets[vertex + 1];
        const size_t count = end - first;
        maxInfluences = std::max(maxInfluences, count);

        if(count > 4){
            ++verticesWithMoreThanFourInfluences;
        }

        double total = 0.0;

        for(uint32_t index = first; index < end; ++index){
            CHECK(mesh.influences[index].bone < mesh.skeleton->bones.size());
            total += mesh.influences[index].weight;
        }

        CHECK(approx(total, 1.0, 1.0e-4));
        CHECK(count == static_cast<size_t>(kExpectedInfluencesPerVertex));
    }

    CHECK(maxInfluences == kExpectedInfluencesPerVertex);
    CHECK(verticesWithMoreThanFourInfluences == mesh.vertices.size());
    CHECK(mesh.influenceOffsets.back() == mesh.influences.size());

    AnimationRuntime runtime;
    AnimatorProp animator;
    animator.clip = "Twist";
    animator.autoplay = true;
    runtime.step(animator, &mesh, 1.0);
    const std::vector<glm::mat4>* palette = runtime.findPalette(&animator, &mesh, mesh.revision);
    CHECK(palette != nullptr && palette->size() == mesh.skeleton->bones.size());
}

void testMaterialParameters(){
    Mesh opaque;
    opaque.loadModel(testModelPath("bend.gltf").string());
    CHECK(!opaque.materials.empty());

    if(!opaque.materials.empty()){
        const MeshMaterial& material = opaque.materials[0];
        CHECK(approx(material.baseColor.x, 0.18, 1.0e-4));
        CHECK(approx(material.baseColor.y, 0.55, 1.0e-4));
        CHECK(approx(material.baseColor.z, 0.85, 1.0e-4));
        CHECK(approx(material.baseColor.w, 1.0, 1.0e-4));
        CHECK(approx(material.metallic, 0.05, 1.0e-4));
        CHECK(approx(material.roughness, 0.55, 1.0e-4));
        CHECK(material.alphaMode == AlphaMode::Opaque);
        CHECK(approx(material.alphaCutoff, 0.0, 1.0e-6));
        CHECK(material.doubleSided);
    }

    Mesh blended;
    blended.loadModel(testModelPath("bend_blend.gltf").string());
    CHECK(!blended.materials.empty());

    if(!blended.materials.empty()){
        const MeshMaterial& material = blended.materials[0];
        // Base color alpha from glTF must not be multiplied by opacity twice.
        CHECK(approx(material.baseColor.w, 0.45, 1.0e-4));
        CHECK(material.alphaMode == AlphaMode::Blend);
        CHECK(approx(material.alphaCutoff, 0.0, 1.0e-6));
        CHECK(approx(material.metallic, 0.05, 1.0e-4));
        CHECK(approx(material.roughness, 0.55, 1.0e-4));
    }
}

} // namespace

int main(){
    testRuntimeBasics();
    testTransportAndLooping();
    testClipSwitchingAndAutoplay();
    testSamplingNearClipEnd();
    testLoaderTwoBones();
    testLoaderNoCaps();
    testMaterialParameters();

    if(failureCount != 0){
        std::fprintf(stderr, "animation_tests: %d check(s) failed\n", failureCount);
        return EXIT_FAILURE;
    }

    std::printf("animation_tests: all checks passed\n");
    return EXIT_SUCCESS;
}
