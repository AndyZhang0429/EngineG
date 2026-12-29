#include "preview/PreviewWorld.hpp"
#include "editor/Strings.hpp"

#include <engine/objects/properties/AnimatorProp.hpp>
#include <engine/objects/properties/AcousticProp.hpp>
#include <engine/objects/properties/AudioEmitterProp.hpp>
#include <engine/objects/properties/AudioSource2DProp.hpp>
#include <engine/objects/properties/Light.hpp>
#include <engine/objects/properties/Mesh.hpp>
#include <engine/objects/properties/RecorderProp.hpp>
#include <engine/objects/properties/Shader.hpp>

#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace editor {

namespace {

class PreviewGroup3D final : public BasicObject {
};

class PreviewMesh3D final : public BasicObject, registerProperty(MeshProp), registerProperty(ShaderProp) {
};

class PreviewSkinnedMesh3D final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(AnimatorProp) {
};

class PreviewLight3D final : public BasicObject, registerProperty(LightProp) {
};

class PreviewMeshLight3D final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(LightProp) {
};

class PreviewSkinnedMeshLight3D final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(AnimatorProp),
    registerProperty(LightProp) {
};

class PreviewAudioEmitter3D final : public BasicObject, registerProperty(AudioEmitterProp) {
};

class PreviewAcoustic3D final : public BasicObject, registerProperty(AcousticProp) {
};

class PreviewRecorder3D final : public BasicObject, registerProperty(RecorderProp) {
};

class PreviewAudioSource2D final : public BasicObject2D, registerProperty(AudioSource2DProp) {
};

Transform toTransform(const TransformData& data){
    Transform transform;
    transform.translate = {data.translate[0], data.translate[1], data.translate[2]};
    transform.rotate = {data.rotate[0], data.rotate[1], data.rotate[2], data.rotate[3]};
    transform.scale = {data.scale[0], data.scale[1], data.scale[2]};
    return transform;
}

glm::mat4 toMatrix(const TransformData& data){
    const glm::quat rotation(
        static_cast<float>(data.rotate[3]),
        static_cast<float>(data.rotate[0]),
        static_cast<float>(data.rotate[1]),
        static_cast<float>(data.rotate[2])
    );
    return glm::translate(
               glm::mat4(1.0f),
               glm::vec3(
                   static_cast<float>(data.translate[0]),
                   static_cast<float>(data.translate[1]),
                   static_cast<float>(data.translate[2])
               )
           )
        * glm::mat4_cast(rotation)
        * glm::scale(
            glm::mat4(1.0f),
            glm::vec3(
                static_cast<float>(data.scale[0]),
                static_cast<float>(data.scale[1]),
                static_cast<float>(data.scale[2])
            )
        );
}

bool computeMeshBounds(
    const Mesh& mesh,
    glm::vec3& minimum,
    glm::vec3& maximum
){
    if(mesh.vertices.empty()){
        return false;
    }
    minimum = glm::vec3(std::numeric_limits<float>::max());
    maximum = glm::vec3(std::numeric_limits<float>::lowest());
    for(const Vec3& vertex : mesh.vertices){
        const glm::vec3 point(
            static_cast<float>(vertex.x),
            static_cast<float>(vertex.y),
            static_cast<float>(vertex.z)
        );
        minimum = glm::min(minimum, point);
        maximum = glm::max(maximum, point);
    }
    return true;
}

bool rayIntersectsAabb(
    const glm::vec3& origin,
    const glm::vec3& direction,
    const glm::vec3& minimum,
    const glm::vec3& maximum,
    float& nearDistance,
    float& farDistance
){
    nearDistance = 0.0f;
    farDistance = std::numeric_limits<float>::max();
    for(int axis = 0; axis < 3; ++axis){
        if(std::fabs(direction[axis]) < 1.0e-8f){
            if(origin[axis] < minimum[axis] ||
               origin[axis] > maximum[axis]){
                return false;
            }
            continue;
        }
        const float inverse = 1.0f / direction[axis];
        float first = (minimum[axis] - origin[axis]) * inverse;
        float second = (maximum[axis] - origin[axis]) * inverse;
        if(first > second){
            std::swap(first, second);
        }
        nearDistance = std::max(nearDistance, first);
        farDistance = std::min(farDistance, second);
        if(nearDistance > farDistance){
            return false;
        }
    }
    return farDistance >= 0.0f;
}

bool rayIntersectsTriangle(
    const glm::vec3& origin,
    const glm::vec3& direction,
    const glm::vec3& first,
    const glm::vec3& second,
    const glm::vec3& third,
    float& distance
){
    const glm::vec3 edge1 = second - first;
    const glm::vec3 edge2 = third - first;
    const glm::vec3 pvec = glm::cross(direction, edge2);
    const float determinant = glm::dot(edge1, pvec);
    if(std::fabs(determinant) < 1.0e-8f){
        return false;
    }
    const float inverse = 1.0f / determinant;
    const glm::vec3 tvec = origin - first;
    const float u = glm::dot(tvec, pvec) * inverse;
    if(u < 0.0f || u > 1.0f){
        return false;
    }
    const glm::vec3 qvec = glm::cross(tvec, edge1);
    const float v = glm::dot(direction, qvec) * inverse;
    if(v < 0.0f || u + v > 1.0f){
        return false;
    }
    distance = glm::dot(edge2, qvec) * inverse;
    return distance > 0.0f;
}

Vec3 toVec3(const std::array<double, 3>& values){
    return {values[0], values[1], values[2]};
}

void copyLight(const LightPropData& data, LightProp& prop){
    prop.light.type = data.type == "point" ? LightType::Point : LightType::Directional;
    prop.light.color = toVec3(data.color);
    prop.light.intensity = data.intensity;
    prop.light.range = data.range;
}

void copyAnimator(const AnimatorPropData& data, AnimatorProp& animator){
    animator.clip = data.clip;
    animator.speed = data.speed;
    animator.loop = data.loop;
    animator.autoplay = data.autoplay;
}

void copyAudioEmitter(const AudioEmitterPropData& data, AudioEmitterProp& emitter){
    emitter.clip = data.clip;
    emitter.autoplay = data.autoplay;
    emitter.loop = data.loop;
    emitter.volume = data.volume;
    emitter.pitch = data.pitch;
    emitter.attenuationModel = data.attenuationModel == "linear"
        ? AudioEmitterProp::AttenuationModel::Linear
        : (data.attenuationModel == "exponential"
            ? AudioEmitterProp::AttenuationModel::Exponential
            : AudioEmitterProp::AttenuationModel::Inverse);
    emitter.minDistance = data.minDistance;
    emitter.maxDistance = data.maxDistance;
    emitter.rolloff = data.rolloff;
    emitter.innerAngle = data.innerAngle;
    emitter.outerAngle = data.outerAngle;
    emitter.outerGain = data.outerGain;
    emitter.doppler = data.doppler;
    emitter.occlusion = data.occlusion;
    emitter.reflections = data.reflections;
}

void copyAcoustic(const AcousticPropData& data, AcousticProp& acoustic){
    acoustic.enabled = data.enabled;
    acoustic.geometry = data.geometry == "mesh"
        ? AcousticProp::Geometry::Mesh
        : (data.geometry == "box"
            ? AcousticProp::Geometry::Box
            : AcousticProp::Geometry::Auto);
    for(std::size_t band = 0; band < 3; ++band){
        acoustic.absorption[band] = static_cast<float>(data.absorption[band]);
        acoustic.transmission[band] = static_cast<float>(data.transmission[band]);
    }
    acoustic.scattering = static_cast<float>(data.scattering);
}

void copyAudioSource2D(const AudioSource2DPropData& data, AudioSource2DProp& source){
    source.clip = data.clip;
    source.autoplay = data.autoplay;
    source.loop = data.loop;
    source.volume = data.volume;
    source.pitch = data.pitch;
    source.pan = data.pan;
}

} // namespace

EditorCamera3D::EditorCamera3D(){
    camera.fov = 1.0471975511965976;
    camera.nearPlane = 0.05;
    camera.farPlane = 2000.0;
    camera.rayTracing = false;
    camera.rayTracingSupersampling = 1;

    transform.translate = {0.0, 2.5, 8.0};
    const glm::quat rotation = glm::angleAxis(
        glm::radians(-15.0f),
        glm::vec3(1.0f, 0.0f, 0.0f)
    );
    transform.rotate = {rotation.x, rotation.y, rotation.z, rotation.w};
}

PreviewWorld::PreviewWorld(){
    editorCamera_.pipe = &viewportPipe_;
    viewportCanvas_.canvas.pipe = &viewportPipe_;
    root2D_.const_children.push_back(&viewportCanvas_);
}

void PreviewWorld::clear(){
    root3D_.const_children.clear();
    root2D_.const_children.clear();
    root2D_.const_children.push_back(&viewportCanvas_);
    objects_.clear();
    byId_.clear();
    audioEmitterById_.clear();
    acousticById_.clear();
    recorderById_.clear();
    audioSource2DById_.clear();
    audio2DObjects_.clear();
    localBounds_.clear();
    errors_.clear();
}

int PreviewWorld::objectIdFor(const BasicObject* object) const{
    if(object == nullptr){
        return 0;
    }
    for(const auto& entry : byId_){
        if(entry.second == object){
            return entry.first;
        }
    }
    return 0;
}

const void* PreviewWorld::audioEmitterOwner(int objectId) const{
    const auto it = audioEmitterById_.find(objectId);
    if(it == audioEmitterById_.end() || it->second == nullptr){
        return nullptr;
    }
    return dynamic_cast<const AudioEmitterProp*>(it->second);
}

const void* PreviewWorld::audioSource2DOwner(int objectId) const{
    const auto it = audioSource2DById_.find(objectId);
    if(it == audioSource2DById_.end() || it->second == nullptr){
        return nullptr;
    }
    return dynamic_cast<const AudioSource2DProp*>(it->second);
}

const void* PreviewWorld::recorderOwner(int objectId) const{
    const auto it = recorderById_.find(objectId);
    if(it == recorderById_.end() || it->second == nullptr){
        return nullptr;
    }
    return dynamic_cast<const RecorderProp*>(it->second);
}

void PreviewWorld::setViewportRect(float x, float y, float width, float height){
    viewportCanvas_.transform2D.position = {x, y, 0.0};
    viewportCanvas_.transform2D.width = width;
    viewportCanvas_.transform2D.height = height;
}

int PreviewWorld::pickObject(
    const Project& project,
    const glm::vec3& rayOrigin,
    const glm::vec3& rayDirection,
    float& hitDistance
) const{
    hitDistance = std::numeric_limits<float>::max();
    const ObjectData* root = project.findObject(project.engine.world3D);
    if(root == nullptr){
        return 0;
    }

    int bestId = 0;
    float bestDistance = std::numeric_limits<float>::max();
    std::unordered_set<int> visited;
    const auto visit =
        [&](auto&& self, int id, const glm::mat4& parentWorld) -> void {
            const ObjectData* data = project.findObject(id);
            if(data == nullptr ||
               data->world != World::ThreeD ||
               !visited.insert(id).second){
                return;
            }

            glm::mat4 world = parentWorld;
            if(data->transform.has_value()){
                world *= toMatrix(*data->transform);
            }

            if(data->props.mesh.has_value()){
                const auto previewIterator = byId_.find(id);
                if(previewIterator != byId_.end()){
                    MeshProp* meshProp =
                        dynamic_cast<MeshProp*>(previewIterator->second);
                    if(meshProp != nullptr &&
                       !meshProp->mesh.vertices.empty() &&
                       !meshProp->mesh.faces.empty()){
                        const glm::mat4 inverseWorld = glm::inverse(world);
                        const glm::vec3 localOrigin = glm::vec3(
                            inverseWorld * glm::vec4(rayOrigin, 1.0f)
                        );
                        const glm::vec3 localDirection = glm::vec3(
                            inverseWorld * glm::vec4(rayDirection, 0.0f)
                        );

                        glm::vec3 minimum(
                            std::numeric_limits<float>::max()
                        );
                        glm::vec3 maximum(
                            std::numeric_limits<float>::lowest()
                        );
                        for(const Vec3& vertex : meshProp->mesh.vertices){
                            const glm::vec3 point(
                                static_cast<float>(vertex.x),
                                static_cast<float>(vertex.y),
                                static_cast<float>(vertex.z)
                            );
                            minimum = glm::min(minimum, point);
                            maximum = glm::max(maximum, point);
                        }

                        float nearDistance = 0.0f;
                        float farDistance = 0.0f;
                        if(rayIntersectsAabb(
                               localOrigin,
                               localDirection,
                               minimum,
                               maximum,
                               nearDistance,
                               farDistance
                           )){
                            for(const Face& face : meshProp->mesh.faces){
                                if(face.v1 >= meshProp->mesh.vertices.size() ||
                                   face.v2 >= meshProp->mesh.vertices.size() ||
                                   face.v3 >= meshProp->mesh.vertices.size()){
                                    continue;
                                }
                                const Vec3& a =
                                    meshProp->mesh.vertices[face.v1];
                                const Vec3& b =
                                    meshProp->mesh.vertices[face.v2];
                                const Vec3& c =
                                    meshProp->mesh.vertices[face.v3];
                                float distance = 0.0f;
                                if(rayIntersectsTriangle(
                                       localOrigin,
                                       localDirection,
                                       glm::vec3(
                                           static_cast<float>(a.x),
                                           static_cast<float>(a.y),
                                           static_cast<float>(a.z)
                                       ),
                                       glm::vec3(
                                           static_cast<float>(b.x),
                                           static_cast<float>(b.y),
                                           static_cast<float>(b.z)
                                       ),
                                       glm::vec3(
                                           static_cast<float>(c.x),
                                           static_cast<float>(c.y),
                                           static_cast<float>(c.z)
                                       ),
                                       distance
                                   ) &&
                                   distance < bestDistance){
                                    bestDistance = distance;
                                    bestId = id;
                                }
                            }
                        }
                    }
                }
            }

            for(const int childId : data->children){
                self(self, childId, world);
            }
        };

    visit(visit, root->id, glm::mat4(1.0f));
    if(bestId != 0){
        hitDistance = bestDistance;
    }
    return bestId;
}

bool PreviewWorld::computeObjectBounds(
    const Project& project,
    int objectId,
    glm::vec3& minimum,
    glm::vec3& maximum
) const{
    const ObjectData* selected = project.findObject(objectId);
    if(selected == nullptr || selected->world != World::ThreeD){
        return false;
    }

    bool found = false;
    glm::vec3 unionMinimum(std::numeric_limits<float>::max());
    glm::vec3 unionMaximum(std::numeric_limits<float>::lowest());
    std::unordered_set<int> visited;
    const auto visit =
        [&](auto&& self, int id, const glm::mat4& parentWorld) -> void {
            const ObjectData* data = project.findObject(id);
            if(data == nullptr ||
               data->world != World::ThreeD ||
               !visited.insert(id).second){
                return;
            }

            glm::mat4 world = parentWorld;
            if(data->transform.has_value()){
                world *= toMatrix(*data->transform);
            }

            const auto boundsIterator = localBounds_.find(id);
            if(boundsIterator != localBounds_.end()){
                const LocalBounds& bounds = boundsIterator->second;
                for(int corner = 0; corner < 8; ++corner){
                    const glm::vec3 point(
                        (corner & 1) != 0
                            ? bounds.maximum.x
                            : bounds.minimum.x,
                        (corner & 2) != 0
                            ? bounds.maximum.y
                            : bounds.minimum.y,
                        (corner & 4) != 0
                            ? bounds.maximum.z
                            : bounds.minimum.z
                    );
                    const glm::vec3 worldPoint(
                        world * glm::vec4(point, 1.0f)
                    );
                    unionMinimum = glm::min(unionMinimum, worldPoint);
                    unionMaximum = glm::max(unionMaximum, worldPoint);
                    found = true;
                }
            }

            for(const int childId : data->children){
                self(self, childId, world);
            }
        };
    visit(visit, selected->id, glm::mat4(1.0f));

    if(found){
        minimum = unionMinimum;
        maximum = unionMaximum;
    }
    return found;
}

void PreviewWorld::rebuild(const Project& project, const std::filesystem::path& projectRoot){
    clear();

    std::unordered_set<int> visited;

    const auto buildObject = [&](auto&& self, int id, BasicObject* parentPreview) -> void {
        const ObjectData* data = project.findObject(id);
        if(data == nullptr || data->world != World::ThreeD || !visited.insert(id).second){
            return;
        }

        const bool hasMesh = data->props.mesh.has_value();
        const bool hasLight = data->props.light.has_value();
        const bool hasAnimator = data->props.animator.has_value();

        std::unique_ptr<BasicObject> preview;
        if(hasMesh && hasAnimator && hasLight){
            preview = std::make_unique<PreviewSkinnedMeshLight3D>();
        }else if(hasMesh && hasAnimator){
            preview = std::make_unique<PreviewSkinnedMesh3D>();
        }else if(hasMesh && hasLight){
            preview = std::make_unique<PreviewMeshLight3D>();
        }else if(hasMesh){
            preview = std::make_unique<PreviewMesh3D>();
        }else if(hasLight){
            preview = std::make_unique<PreviewLight3D>();
        }else{
            preview = std::make_unique<PreviewGroup3D>();
        }

        BasicObject* raw = preview.get();
        raw->hidden = data->hidden;
        if(data->transform.has_value()){
            raw->transform = toTransform(*data->transform);
        }

        if(hasMesh){
            MeshProp* meshProp = dynamic_cast<MeshProp*>(raw);
            ShaderProp* shaderProp = dynamic_cast<ShaderProp*>(raw);
            if(shaderProp != nullptr){
                shaderProp->shader.configFile = "mesh.json";
            }
            if(meshProp != nullptr){
                meshProp->mesh.color = toVec3(data->props.mesh->color);
                if(!data->props.mesh->source.empty()){
                    const std::filesystem::path modelPath =
                        projectRoot / "Assets" / "Models"
                        / std::filesystem::path(data->props.mesh->source);
                    try{
                        meshProp->mesh.loadModel(modelPath.string());
                    }catch(const std::exception& exception){
                        errors_ += Strings::format(
                            "engineg.preview.error.model",
                            data->props.mesh->source,
                            exception.what()
                        );
                        meshProp->mesh = Mesh{};
                    }
                }
                LocalBounds bounds;
                if(computeMeshBounds(
                       meshProp->mesh,
                       bounds.minimum,
                       bounds.maximum
                   )){
                    localBounds_[id] = bounds;
                }
            }
        }

        if(hasLight){
            if(LightProp* lightProp = dynamic_cast<LightProp*>(raw)){
                copyLight(*data->props.light, *lightProp);
            }
        }

        if(hasAnimator){
            if(AnimatorProp* animator = dynamic_cast<AnimatorProp*>(raw)){
                copyAnimator(*data->props.animator, *animator);
            }
        }

        objects_.push_back(std::move(preview));
        byId_[id] = raw;

        if(parentPreview != nullptr){
            parentPreview->const_children.push_back(raw);
        }else{
            root3D_.const_children.push_back(raw);
        }

        // Invisible audio-only children inherit the owning object's world
        // transform so the scene preview can drive the engine audio part.
        if(data->props.audioEmitter.has_value()){
            auto audio = std::make_unique<PreviewAudioEmitter3D>();
            copyAudioEmitter(*data->props.audioEmitter, *audio);
            BasicObject* audioRaw = audio.get();
            raw->const_children.push_back(audioRaw);
            audioEmitterById_[id] = audioRaw;
            objects_.push_back(std::move(audio));
        }
        if(data->props.acoustic.has_value()){
            auto audio = std::make_unique<PreviewAcoustic3D>();
            copyAcoustic(*data->props.acoustic, *audio);
            BasicObject* audioRaw = audio.get();
            raw->const_children.push_back(audioRaw);
            acousticById_[id] = audioRaw;
            objects_.push_back(std::move(audio));
        }
        if(data->props.recorder.has_value()){
            auto audio = std::make_unique<PreviewRecorder3D>();
            BasicObject* audioRaw = audio.get();
            raw->const_children.push_back(audioRaw);
            recorderById_[id] = audioRaw;
            objects_.push_back(std::move(audio));
        }

        for(const int childId : data->children){
            self(self, childId, raw);
        }
    };

    if(project.findObject(project.engine.world3D) != nullptr){
        buildObject(buildObject, project.engine.world3D, nullptr);
    }

    // Scene preview hides project 2D visuals, but 2D audio sources are not
    // spatialized and still take part in the mix.
    for(const auto& entry : project.objects){
        const ObjectData& data = entry.second;
        if(data.world != World::TwoD || !data.props.audioSource2D.has_value()){
            continue;
        }
        auto audio = std::make_unique<PreviewAudioSource2D>();
        copyAudioSource2D(*data.props.audioSource2D, *audio);
        BasicObject2D* audioRaw = audio.get();
        root2D_.const_children.push_back(audioRaw);
        audioSource2DById_[entry.first] = audioRaw;
        audio2DObjects_.push_back(std::move(audio));
    }
}

void PreviewWorld::sync(const Project& project){
    for(const auto& entry : byId_){
        const ObjectData* data = project.findObject(entry.first);
        BasicObject* preview = entry.second;
        if(data == nullptr || preview == nullptr){
            continue;
        }
        if(data->transform.has_value()){
            preview->transform = toTransform(*data->transform);
        }
        preview->hidden = data->hidden;
        if(data->props.mesh.has_value()){
            if(MeshProp* meshProp = dynamic_cast<MeshProp*>(preview)){
                meshProp->mesh.color = toVec3(data->props.mesh->color);
            }
        }
        if(data->props.light.has_value()){
            if(LightProp* lightProp = dynamic_cast<LightProp*>(preview)){
                copyLight(*data->props.light, *lightProp);
            }
        }
        if(data->props.animator.has_value()){
            if(AnimatorProp* animator = dynamic_cast<AnimatorProp*>(preview)){
                copyAnimator(*data->props.animator, *animator);
            }
        }
    }
    for(const auto& entry : audioEmitterById_){
        const ObjectData* data = project.findObject(entry.first);
        if(data == nullptr || !data->props.audioEmitter.has_value()){
            continue;
        }
        if(AudioEmitterProp* emitter = dynamic_cast<AudioEmitterProp*>(entry.second)){
            copyAudioEmitter(*data->props.audioEmitter, *emitter);
        }
    }
    for(const auto& entry : acousticById_){
        const ObjectData* data = project.findObject(entry.first);
        if(data == nullptr || !data->props.acoustic.has_value()){
            continue;
        }
        if(AcousticProp* acoustic = dynamic_cast<AcousticProp*>(entry.second)){
            copyAcoustic(*data->props.acoustic, *acoustic);
        }
    }
    for(const auto& entry : audioSource2DById_){
        const ObjectData* data = project.findObject(entry.first);
        if(data == nullptr || !data->props.audioSource2D.has_value()){
            continue;
        }
        if(AudioSource2DProp* source = dynamic_cast<AudioSource2DProp*>(entry.second)){
            copyAudioSource2D(*data->props.audioSource2D, *source);
        }
    }
}

} // namespace editor
