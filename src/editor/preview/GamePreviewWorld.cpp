#include "preview/GamePreviewWorld.hpp"
#include "editor/Strings.hpp"

#include <engine/objects/Canvas.hpp>
#include <engine/objects/properties/AnimatorProp.hpp>
#include <engine/objects/properties/Camera.hpp>
#include <engine/objects/properties/GraphicPipeInput.hpp>
#include <engine/objects/properties/Light.hpp>
#include <engine/objects/properties/Mesh.hpp>
#include <engine/objects/properties/ParticleSystem2DProp.hpp>
#include <engine/objects/properties/ParticleSystemProp.hpp>
#include <engine/objects/properties/Rect2D.hpp>
#include <engine/objects/properties/Shader.hpp>
#include <engine/objects/properties/SpriteProp.hpp>
#include <engine/objects/properties/SvgProp.hpp>
#include <engine/objects/properties/Text3DProp.hpp>
#include <engine/objects/properties/TextProp.hpp>
#include <engine/objects/properties/VideoProp.hpp>

#include <algorithm>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace editor {

namespace {

class GameGroup3D final : public BasicObject {
};

class GameMesh3D final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp) {
};

class GameSkinnedMesh3D final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(AnimatorProp) {
};

class GameLight3D final : public BasicObject, registerProperty(LightProp) {
};


class GameMeshLight3D final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(LightProp) {
};

class GameSkinnedMeshLight3D final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(AnimatorProp),
    registerProperty(LightProp) {
};

class GameCamera3D final :
    public BasicObject,
    registerProperty(CameraProp),
    registerProperty(GraphicPipeInputProp) {
};

class GameCameraMesh3D final :
    public BasicObject,
    registerProperty(CameraProp),
    registerProperty(GraphicPipeInputProp),
    registerProperty(MeshProp),
    registerProperty(ShaderProp) {
};

class GameCameraLight3D final :
    public BasicObject,
    registerProperty(CameraProp),
    registerProperty(GraphicPipeInputProp),
    registerProperty(LightProp) {
};

class GameCameraMeshLight3D final :
    public BasicObject,
    registerProperty(CameraProp),
    registerProperty(GraphicPipeInputProp),
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(LightProp) {
};

class GameParticle3D final :
    public BasicObject,
    registerProperty(ParticleSystemProp) {
};

class GameParticleLight3D final :
    public BasicObject,
    registerProperty(ParticleSystemProp),
    registerProperty(LightProp) {
};

class GameMeshParticle3D final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(ParticleSystemProp) {
};

class GameMeshParticleLight3D final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(ParticleSystemProp),
    registerProperty(LightProp) {
};

class GameSkinnedMeshParticle3D final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(AnimatorProp),
    registerProperty(ParticleSystemProp) {
};

class GameSkinnedMeshParticleLight3D final :
    public BasicObject,
    registerProperty(MeshProp),
    registerProperty(ShaderProp),
    registerProperty(AnimatorProp),
    registerProperty(ParticleSystemProp),
    registerProperty(LightProp) {
};

class GameGroup2D final : public BasicObject2D {
};

class GameRect2D final : public BasicObject2D, registerProperty(Rect2DProp) {
};

class GameCanvas2D final : public BasicObject2D, registerProperty(CanvasProp) {
};

class GameRectCanvas2D final :
    public BasicObject2D,
    registerProperty(Rect2DProp),
    registerProperty(CanvasProp) {
};

class GameRectParticle2D final :
    public BasicObject2D,
    registerProperty(Rect2DProp),
    registerProperty(ParticleSystem2DProp) {
};

class GameRectParticleCanvas2D final :
    public BasicObject2D,
    registerProperty(Rect2DProp),
    registerProperty(ParticleSystem2DProp),
    registerProperty(CanvasProp) {
};

class GameSprite2D final : public BasicObject2D, registerProperty(SpriteProp) {
};

class GameVideo2D final : public BasicObject2D, registerProperty(VideoProp) {
};

class GameParticle2D final :
    public BasicObject2D,
    registerProperty(ParticleSystem2DProp) {
};

class GameSpriteParticle2D final :
    public BasicObject2D,
    registerProperty(SpriteProp),
    registerProperty(ParticleSystem2DProp) {
};

class GameVideoParticle2D final :
    public BasicObject2D,
    registerProperty(VideoProp),
    registerProperty(ParticleSystem2DProp) {
};

class GameSpriteCanvas2D final :
    public BasicObject2D,
    registerProperty(SpriteProp),
    registerProperty(CanvasProp) {
};

class GameVideoCanvas2D final :
    public BasicObject2D,
    registerProperty(VideoProp),
    registerProperty(CanvasProp) {
};

class GameSpriteParticleCanvas2D final :
    public BasicObject2D,
    registerProperty(SpriteProp),
    registerProperty(ParticleSystem2DProp),
    registerProperty(CanvasProp) {
};

class GameSvg2D final : public BasicObject2D, registerProperty(SvgProp) {
};

class GameSvgParticle2D final :
    public BasicObject2D,
    registerProperty(SvgProp),
    registerProperty(ParticleSystem2DProp) {
};

class GameSvgCanvas2D final :
    public BasicObject2D,
    registerProperty(SvgProp),
    registerProperty(CanvasProp) {
};

class GameSvgParticleCanvas2D final :
    public BasicObject2D,
    registerProperty(SvgProp),
    registerProperty(ParticleSystem2DProp),
    registerProperty(CanvasProp) {
};

class GameVideoParticleCanvas2D final :
    public BasicObject2D,
    registerProperty(VideoProp),
    registerProperty(ParticleSystem2DProp),
    registerProperty(CanvasProp) {
};

class GameParticleCanvas2D final :
    public BasicObject2D,
    registerProperty(ParticleSystem2DProp),
    registerProperty(CanvasProp) {
};

// Property combinations are composed generically so a text property can be
// attached to any existing preview object without enumerating every property
// power set above.
template<typename... Props>
class GamePreview3DObject final : public BasicObject, registerProperty(Props)... {
};

template<typename... Props>
class GamePreview2DObject final : public BasicObject2D, registerProperty(Props)... {
};

template<typename... Props>
std::unique_ptr<BasicObject> makePreview3D(bool withText){
    if(withText){
        return std::make_unique<GamePreview3DObject<Props..., Text3DProp>>();
    }
    return std::make_unique<GamePreview3DObject<Props...>>();
}

template<typename... Props>
std::unique_ptr<BasicObject2D> makePreview2D(bool withText){
    if(withText){
        return std::make_unique<GamePreview2DObject<Props..., TextProp>>();
    }
    return std::make_unique<GamePreview2DObject<Props...>>();
}

Transform toTransform(const TransformData& data){
    Transform transform;
    transform.translate = {data.translate[0], data.translate[1], data.translate[2]};
    transform.rotate = {data.rotate[0], data.rotate[1], data.rotate[2], data.rotate[3]};
    transform.scale = {data.scale[0], data.scale[1], data.scale[2]};
    return transform;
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

void copyCamera(const CameraPropData& data, CameraProp& camera){
    camera.camera.fov = data.fov;
    camera.camera.nearPlane = data.nearPlane;
    camera.camera.farPlane = data.farPlane;
    // Stopped preview worlds are always rasterized. The generated runtime
    // constructs its own camera objects and applies the project ray-tracing
    // setting when the game is actually started.
    camera.camera.rayTracing = false;
    camera.camera.rayTracingSupersampling = data.rayTracingSupersampling;
    camera.camera.raytracingShader = data.raytracingShader;
}

void copyAnimator(const AnimatorPropData& data, AnimatorProp& animator){
    animator.clip = data.clip;
    animator.speed = data.speed;
    animator.loop = data.loop;
    animator.autoplay = data.autoplay;
}

void copyMesh(const MeshPropData& data, const std::filesystem::path& projectRoot, MeshProp& meshProp, std::string& errors){
    meshProp.mesh.color = toVec3(data.color);
    if(data.source.empty()){
        return;
    }
    const std::filesystem::path modelPath =
        projectRoot / "Assets" / "Models" / std::filesystem::path(data.source);
    try{
        meshProp.mesh.loadModel(modelPath.string());
    }catch(const std::exception& exception){
        errors += Strings::format(
            "engineg.preview.error.model",
            data.source,
            exception.what()
        );
        meshProp.mesh = Mesh{};
    }
}

} // namespace

GamePreviewWorld::GamePreviewWorld() = default;

void GamePreviewWorld::clear(){
    root3D_.const_children.clear();
    root2D_.const_children.clear();
    objects3D_.clear();
    objects2D_.clear();
    pipes_.clear();
    viewportCanvases_.clear();
    byId3D_.clear();
    byId2D_.clear();
    projectPipes_.clear();
    errors_.clear();
}

BasicObject* GamePreviewWorld::object3D(int projectId) const{
    const auto it = byId3D_.find(projectId);
    return it != byId3D_.end() ? it->second : nullptr;
}

BasicObject2D* GamePreviewWorld::object2D(int projectId) const{
    const auto it = byId2D_.find(projectId);
    return it != byId2D_.end() ? it->second : nullptr;
}

int GamePreviewWorld::objectIdFor(const BasicObject* object) const{
    if(object == nullptr){
        return 0;
    }
    for(const auto& entry : byId3D_){
        if(entry.second == object){
            return entry.first;
        }
    }
    return 0;
}

void GamePreviewWorld::rebuild(const Project& project, const std::filesystem::path& projectRoot){
    clear();

    for(const PipeData& pipe : project.engine.pipes){
        auto object = std::make_unique<GraphicPipe>();
        projectPipes_[pipe.id] = object.get();
        pipes_.push_back(std::move(object));
    }

    bool hasProjectCamera = false;
    for(const auto& entry : project.objects){
        if(entry.second.world == World::ThreeD &&
           entry.second.props.camera.has_value()){
            hasProjectCamera = true;
            break;
        }
    }

    std::unordered_set<int> visited3D;
    const auto build3D = [&](auto&& self, int id, BasicObject* parentPreview) -> void {
        const ObjectData* data = project.findObject(id);
        if(data == nullptr || data->world != World::ThreeD || !visited3D.insert(id).second){
            return;
        }

        const bool hasCamera = data->props.camera.has_value();
        const bool hasMesh = data->props.mesh.has_value();
        const bool hasLight = data->props.light.has_value();
        const bool hasAnimator = data->props.animator.has_value();
        const bool hasParticle = data->props.particleSystem.has_value();
        const bool hasText = data->props.text3D.has_value();

        std::unique_ptr<BasicObject> preview;
        if(hasCamera){
            if(hasMesh && hasLight){
                preview = makePreview3D<
                    CameraProp, GraphicPipeInputProp, MeshProp, ShaderProp, LightProp
                >(hasText);
            }else if(hasMesh){
                preview = makePreview3D<
                    CameraProp, GraphicPipeInputProp, MeshProp, ShaderProp
                >(hasText);
            }else if(hasLight){
                preview = makePreview3D<
                    CameraProp, GraphicPipeInputProp, LightProp
                >(hasText);
            }else{
                preview = makePreview3D<CameraProp, GraphicPipeInputProp>(hasText);
            }
        }else if(hasParticle && hasMesh && hasAnimator && hasLight){
            preview = makePreview3D<
                MeshProp, ShaderProp, AnimatorProp, ParticleSystemProp, LightProp
            >(hasText);
        }else if(hasParticle && hasMesh && hasAnimator){
            preview = makePreview3D<
                MeshProp, ShaderProp, AnimatorProp, ParticleSystemProp
            >(hasText);
        }else if(hasParticle && hasMesh && hasLight){
            preview = makePreview3D<
                MeshProp, ShaderProp, ParticleSystemProp, LightProp
            >(hasText);
        }else if(hasParticle && hasMesh){
            preview = makePreview3D<
                MeshProp, ShaderProp, ParticleSystemProp
            >(hasText);
        }else if(hasParticle && hasLight){
            preview = makePreview3D<
                ParticleSystemProp, LightProp
            >(hasText);
        }else if(hasParticle){
            preview = makePreview3D<ParticleSystemProp>(hasText);
        }else if(hasMesh && hasAnimator && hasLight){
            preview = makePreview3D<
                MeshProp, ShaderProp, AnimatorProp, LightProp
            >(hasText);
        }else if(hasMesh && hasAnimator){
            preview = makePreview3D<
                MeshProp, ShaderProp, AnimatorProp
            >(hasText);
        }else if(hasMesh && hasLight){
            preview = makePreview3D<
                MeshProp, ShaderProp, LightProp
            >(hasText);
        }else if(hasMesh){
            preview = makePreview3D<MeshProp, ShaderProp>(hasText);
        }else if(hasLight){
            preview = makePreview3D<LightProp>(hasText);
        }else{
            preview = makePreview3D<>(hasText);
        }

        BasicObject* raw = preview.get();
        raw->hidden = data->hidden;
        if(data->transform.has_value()){
            raw->transform = toTransform(*data->transform);
        }

        if(data->props.camera.has_value()){
            if(CameraProp* camera = dynamic_cast<CameraProp*>(raw)){
                copyCamera(*data->props.camera, *camera);
            }
        }
        if(data->props.mesh.has_value()){
            if(MeshProp* mesh = dynamic_cast<MeshProp*>(raw)){
                copyMesh(*data->props.mesh, projectRoot, *mesh, errors_);
            }
            if(ShaderProp* shader = dynamic_cast<ShaderProp*>(raw)){
                shader->shader.configFile = "mesh.json";
            }
        }
        if(data->props.light.has_value()){
            if(LightProp* light = dynamic_cast<LightProp*>(raw)){
                copyLight(*data->props.light, *light);
            }
        }
        if(data->props.animator.has_value() && !hasCamera){
            if(AnimatorProp* animator = dynamic_cast<AnimatorProp*>(raw)){
                copyAnimator(*data->props.animator, *animator);
            }
        }
        if(data->props.particleSystem.has_value()){
            if(ParticleSystemProp* particles =
                   dynamic_cast<ParticleSystemProp*>(raw)){
                const ParticleSystemPropData& source =
                    *data->props.particleSystem;
                particles->texture = source.texture;
                particles->maxParticles = source.maxParticles;
                particles->duration = source.duration;
                particles->loop = source.loop;
                particles->autoplay = source.autoplay;
                particles->emissionRate = source.emissionRate;
                particles->burstCount = source.burstCount;
                particles->lifetime = {source.lifetime[0], source.lifetime[1]};
                particles->startSpeed = {source.startSpeed[0], source.startSpeed[1]};
                particles->startSize = {source.startSize[0], source.startSize[1]};
                particles->startColor = {
                    source.startColor[0], source.startColor[1],
                    source.startColor[2], source.startColor[3]
                };
                particles->endColor = {
                    source.endColor[0], source.endColor[1],
                    source.endColor[2], source.endColor[3]
                };
                particles->gravity = {source.gravity[0], source.gravity[1], source.gravity[2]};
                particles->shape = source.shape == "sphere"
                    ? ParticleSystemProp::Shape::Sphere
                    : (source.shape == "box"
                        ? ParticleSystemProp::Shape::Box
                        : ParticleSystemProp::Shape::Point);
                particles->shapeSize = {
                    source.shapeSize[0], source.shapeSize[1], source.shapeSize[2]
                };
                particles->simulateInWorldSpace = source.simulateInWorldSpace;
                particles->blendMode = source.blendMode == "additive"
                    ? ParticleSystemProp::BlendMode::Additive
                    : ParticleSystemProp::BlendMode::Alpha;
                particles->seed = source.seed;
            }
        }
        if(data->props.text3D.has_value()){
            if(Text3DProp* text = dynamic_cast<Text3DProp*>(raw)){
                const Text3DPropData& source = *data->props.text3D;
                text->text = source.text;
                text->font = source.font;
                text->fontSize = source.fontSize;
                text->color = {
                    source.color[0], source.color[1], source.color[2], source.color[3]
                };
                text->hAlign = source.hAlign == "center"
                    ? Text3DProp::HAlign::Center
                    : (source.hAlign == "right"
                        ? Text3DProp::HAlign::Right
                        : Text3DProp::HAlign::Left);
                text->vAlign = source.vAlign == "middle"
                    ? Text3DProp::VAlign::Middle
                    : (source.vAlign == "bottom"
                        ? Text3DProp::VAlign::Bottom
                        : Text3DProp::VAlign::Top);
                text->lineSpacing = source.lineSpacing;
                text->maxWidth = source.maxWidth;
                text->billboard = source.billboard;
            }
        }

        objects3D_.push_back(std::move(preview));
        byId3D_[id] = raw;
        if(parentPreview != nullptr){
            parentPreview->const_children.push_back(raw);
        }else{
            root3D_.const_children.push_back(raw);
        }

        for(const int childId : data->children){
            self(self, childId, raw);
        }
    };

    if(project.findObject(project.engine.world3D) != nullptr){
        build3D(build3D, project.engine.world3D, nullptr);
    }

    std::unordered_set<int> visited2D;
    const auto build2D = [&](auto&& self, int id, BasicObject2D* parentPreview) -> void {
        const ObjectData* data = project.findObject(id);
        if(data == nullptr || data->world != World::TwoD || !visited2D.insert(id).second){
            return;
        }

        const bool hasRect = data->props.rect.has_value();
        const bool hasCanvas = data->props.canvas.has_value();
        const bool hasSprite = data->props.sprite.has_value();
        const bool hasSvg = data->props.svg.has_value();
        const bool hasVideo = data->props.video.has_value();
        const bool hasParticle = data->props.particleSystem2D.has_value();
        const bool hasText = data->props.text.has_value();
        std::unique_ptr<BasicObject2D> preview;
        if(hasSvg && hasParticle && hasCanvas){
            preview = makePreview2D<
                SvgProp, ParticleSystem2DProp, CanvasProp
            >(hasText);
        }else if(hasSvg && hasParticle){
            preview = makePreview2D<SvgProp, ParticleSystem2DProp>(hasText);
        }else if(hasSvg && hasCanvas){
            preview = makePreview2D<SvgProp, CanvasProp>(hasText);
        }else if(hasSvg){
            preview = makePreview2D<SvgProp>(hasText);
        }else if(hasSprite && hasParticle && hasCanvas){
            preview = makePreview2D<
                SpriteProp, ParticleSystem2DProp, CanvasProp
            >(hasText);
        }else if(hasSprite && hasParticle){
            preview = makePreview2D<SpriteProp, ParticleSystem2DProp>(hasText);
        }else if(hasSprite && hasCanvas){
            preview = makePreview2D<SpriteProp, CanvasProp>(hasText);
        }else if(hasSprite){
            preview = makePreview2D<SpriteProp>(hasText);
        }else if(hasVideo && hasParticle && hasCanvas){
            preview = makePreview2D<
                VideoProp, ParticleSystem2DProp, CanvasProp
            >(hasText);
        }else if(hasVideo && hasParticle){
            preview = makePreview2D<VideoProp, ParticleSystem2DProp>(hasText);
        }else if(hasVideo && hasCanvas){
            preview = makePreview2D<VideoProp, CanvasProp>(hasText);
        }else if(hasVideo){
            preview = makePreview2D<VideoProp>(hasText);
        }else if(hasRect && hasParticle && hasCanvas){
            preview = makePreview2D<
                Rect2DProp, ParticleSystem2DProp, CanvasProp
            >(hasText);
        }else if(hasRect && hasParticle){
            preview = makePreview2D<Rect2DProp, ParticleSystem2DProp>(hasText);
        }else if(hasRect && hasCanvas){
            preview = makePreview2D<Rect2DProp, CanvasProp>(hasText);
        }else if(hasRect){
            preview = makePreview2D<Rect2DProp>(hasText);
        }else if(hasParticle && hasCanvas){
            preview = makePreview2D<ParticleSystem2DProp, CanvasProp>(hasText);
        }else if(hasCanvas){
            preview = makePreview2D<CanvasProp>(hasText);
        }else if(hasParticle){
            preview = makePreview2D<ParticleSystem2DProp>(hasText);
        }else{
            preview = makePreview2D<>(hasText);
        }

        BasicObject2D* raw = preview.get();
        raw->hidden = data->hidden;
        if(data->transform2D.has_value()){
            raw->transform2D.position = {
                data->transform2D->position[0],
                data->transform2D->position[1],
                data->transform2D->position[2]
            };
            raw->transform2D.width = data->transform2D->width;
            raw->transform2D.height = data->transform2D->height;
        }
        if(data->props.rect.has_value()){
            if(Rect2DProp* rect = dynamic_cast<Rect2DProp*>(raw)){
                const Rect2DPropData& source = *data->props.rect;
                rect->color = {
                    source.color[0], source.color[1], source.color[2], source.color[3]
                };
            }
        }
        if(data->props.canvas.has_value()){
            if(CanvasProp* canvas = dynamic_cast<CanvasProp*>(raw)){
                const int pipeId = data->props.canvas->pipe;
                const auto pipeIt = projectPipes_.find(pipeId);
                if(pipeId > 0 && pipeIt != projectPipes_.end()){
                    canvas->canvas.pipe = pipeIt->second;
                }
            }
        }
        if(data->props.sprite.has_value()){
            if(SpriteProp* sprite = dynamic_cast<SpriteProp*>(raw)){
                const SpritePropData& source = *data->props.sprite;
                sprite->source = source.source;
                sprite->color = {
                    source.color[0], source.color[1], source.color[2], source.color[3]
                };
                sprite->uv = {
                    source.uv[0], source.uv[1], source.uv[2], source.uv[3]
                };
                sprite->filter = source.filter == "nearest"
                    ? SpriteProp::Filter::Nearest
                    : SpriteProp::Filter::Linear;
                sprite->flipX = source.flipX;
                sprite->flipY = source.flipY;
            }
        }
        if(data->props.svg.has_value()){
            if(SvgProp* svg = dynamic_cast<SvgProp*>(raw)){
                const SvgPropData& source = *data->props.svg;
                svg->source = source.source;
                svg->color = {
                    source.color[0], source.color[1], source.color[2], source.color[3]
                };
            }
        }
        if(data->props.video.has_value()){
            if(VideoProp* video = dynamic_cast<VideoProp*>(raw)){
                const VideoPropData& source = *data->props.video;
                video->source = source.source;
                video->loop = source.loop;
                video->autoplay = source.autoplay;
                video->speed = source.speed;
                video->opacity = source.opacity;
                video->fit = source.fit == "stretch"
                    ? VideoProp::Fit::Stretch
                    : (source.fit == "cover"
                        ? VideoProp::Fit::Cover
                        : VideoProp::Fit::Contain);
            }
        }
        if(data->props.particleSystem2D.has_value()){
            if(ParticleSystem2DProp* particles =
                   dynamic_cast<ParticleSystem2DProp*>(raw)){
                const ParticleSystem2DPropData& source =
                    *data->props.particleSystem2D;
                particles->texture = source.texture;
                particles->maxParticles = source.maxParticles;
                particles->duration = source.duration;
                particles->loop = source.loop;
                particles->autoplay = source.autoplay;
                particles->emissionRate = source.emissionRate;
                particles->burstCount = source.burstCount;
                particles->lifetime = {source.lifetime[0], source.lifetime[1]};
                particles->startSpeed = {source.startSpeed[0], source.startSpeed[1]};
                particles->startSize = {source.startSize[0], source.startSize[1]};
                particles->startColor = {
                    source.startColor[0], source.startColor[1],
                    source.startColor[2], source.startColor[3]
                };
                particles->endColor = {
                    source.endColor[0], source.endColor[1],
                    source.endColor[2], source.endColor[3]
                };
                particles->gravity = {source.gravity[0], source.gravity[1]};
                particles->shape = source.shape == "circle"
                    ? ParticleSystem2DProp::Shape::Circle
                    : (source.shape == "rect"
                        ? ParticleSystem2DProp::Shape::Rect
                        : ParticleSystem2DProp::Shape::Point);
                particles->shapeSize = {source.shapeSize[0], source.shapeSize[1]};
                particles->simulateInWorldSpace = source.simulateInWorldSpace;
                particles->blendMode = source.blendMode == "additive"
                    ? ParticleSystem2DProp::BlendMode::Additive
                    : ParticleSystem2DProp::BlendMode::Alpha;
                particles->seed = source.seed;
            }
        }
        if(data->props.text.has_value()){
            if(TextProp* text = dynamic_cast<TextProp*>(raw)){
                const TextPropData& source = *data->props.text;
                text->text = source.text;
                text->font = source.font;
                text->fontSize = source.fontSize;
                text->color = {
                    source.color[0], source.color[1], source.color[2], source.color[3]
                };
                text->hAlign = source.hAlign == "center"
                    ? TextProp::HAlign::Center
                    : (source.hAlign == "right"
                        ? TextProp::HAlign::Right
                        : TextProp::HAlign::Left);
                text->vAlign = source.vAlign == "middle"
                    ? TextProp::VAlign::Middle
                    : (source.vAlign == "bottom"
                        ? TextProp::VAlign::Bottom
                        : TextProp::VAlign::Top);
                text->lineSpacing = source.lineSpacing;
                text->maxWidth = source.maxWidth;
            }
        }

        objects2D_.push_back(std::move(preview));
        byId2D_[id] = raw;
        if(parentPreview != nullptr){
            parentPreview->const_children.push_back(raw);
        }else{
            root2D_.const_children.push_back(raw);
        }

        for(const int childId : data->children){
            self(self, childId, raw);
        }
    };

    if(project.findObject(project.engine.ui2D) != nullptr){
        build2D(build2D, project.engine.ui2D, nullptr);
    }

    // Bind camera inputs and add internal viewport canvases for cameras whose
    // project pipe has no Canvas output (they originally filled the screen).
    for(const auto& entry : project.objects){
        const ObjectData& data = entry.second;
        if(data.world != World::ThreeD || !data.props.camera.has_value()){
            continue;
        }
        const auto previewIt = byId3D_.find(entry.first);
        if(previewIt == byId3D_.end()){
            continue;
        }
        GraphicPipeInputProp* input = dynamic_cast<GraphicPipeInputProp*>(previewIt->second);
        if(input == nullptr){
            continue;
        }

        GraphicPipe* pipe = nullptr;
        int pipeId = 0;
        if(data.props.graphicPipeInput.has_value()){
            pipeId = data.props.graphicPipeInput->pipe;
            const auto pipeIt = projectPipes_.find(pipeId);
            if(pipeId > 0 && pipeIt != projectPipes_.end()){
                pipe = pipeIt->second;
            }
        }
        bool hasPipelineImageLink = false;
        for(const PipelineLinkData& link : project.engine.pipelineLinks){
            if(link.image && link.sourceNode == entry.first &&
               link.sourcePort == "image"){
                hasPipelineImageLink = true;
                break;
            }
        }
        if(pipe == nullptr && hasPipelineImageLink){
            // A tool/source graph connects this camera's image output without
            // a legacy GraphicPipe. The canvas is rendered from the pipeline
            // mapping graph, so do not add the full-viewport fallback canvas.
            input->pipe = nullptr;
            continue;
        }
        if(pipe == nullptr){
            auto internal = std::make_unique<GraphicPipe>();
            pipe = internal.get();
            pipes_.push_back(std::move(internal));
        }
        input->pipe = pipe;

        bool hasProjectCanvas = false;
        if(pipeId > 0){
            for(const auto& twoD : project.objects){
                if(twoD.second.world == World::TwoD &&
                   twoD.second.props.canvas.has_value() &&
                   twoD.second.props.canvas->pipe == pipeId){
                    hasProjectCanvas = true;
                    break;
                }
            }
        }
        if(!hasProjectCanvas){
            auto canvas = std::make_unique<GameCanvas2D>();
            canvas->canvas.pipe = pipe;
            viewportCanvases_.push_back(canvas.get());
            root2D_.const_children.push_back(canvas.get());
            objects2D_.push_back(std::move(canvas));
        }
    }

    // Keep the Game viewport confined to the Game window even when the project
    // has no project camera (the engine would otherwise use a full-window
    // fallback camera).
    if(!hasProjectCamera){
        auto camera = std::make_unique<GameCamera3D>();
        camera->camera.farPlane = 100.0;
        camera->transform.translate = {0.0, 0.0, 4.0};

        auto pipe = std::make_unique<GraphicPipe>();
        camera->pipe = pipe.get();

        auto canvas = std::make_unique<GameCanvas2D>();
        canvas->canvas.pipe = pipe.get();
        viewportCanvases_.push_back(canvas.get());
        root2D_.const_children.push_back(canvas.get());
        objects2D_.push_back(std::move(canvas));

        root3D_.const_children.push_back(camera.get());
        objects3D_.push_back(std::move(camera));
        pipes_.push_back(std::move(pipe));
    }
}

void GamePreviewWorld::sync(
    const Project& project,
    float x,
    float y,
    float width,
    float height
){
    for(const auto& entry : byId3D_){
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
            if(MeshProp* mesh = dynamic_cast<MeshProp*>(preview)){
                mesh->mesh.color = toVec3(data->props.mesh->color);
            }
        }
        if(data->props.light.has_value()){
            if(LightProp* light = dynamic_cast<LightProp*>(preview)){
                copyLight(*data->props.light, *light);
            }
        }
        if(data->props.animator.has_value() && !data->props.camera.has_value()){
            if(AnimatorProp* animator = dynamic_cast<AnimatorProp*>(preview)){
                copyAnimator(*data->props.animator, *animator);
            }
        }
        if(data->props.camera.has_value()){
            if(CameraProp* camera = dynamic_cast<CameraProp*>(preview)){
                copyCamera(*data->props.camera, *camera);
            }
        }
    }

    for(const auto& entry : byId2D_){
        const ObjectData* data = project.findObject(entry.first);
        BasicObject2D* preview = entry.second;
        if(data == nullptr || preview == nullptr){
            continue;
        }
        if(data->transform2D.has_value()){
            preview->transform2D.position = {
                x + data->transform2D->position[0] * width,
                y + data->transform2D->position[1] * height,
                data->transform2D->position[2]
            };
            preview->transform2D.width = data->transform2D->width * width;
            preview->transform2D.height = data->transform2D->height * height;
        }
        preview->hidden = data->hidden;
        if(data->props.rect.has_value()){
            if(Rect2DProp* rect = dynamic_cast<Rect2DProp*>(preview)){
                const Rect2DPropData& source = *data->props.rect;
                rect->color = {
                    source.color[0], source.color[1], source.color[2], source.color[3]
                };
            }
        }
        if(data->props.sprite.has_value()){
            if(SpriteProp* sprite = dynamic_cast<SpriteProp*>(preview)){
                const SpritePropData& source = *data->props.sprite;
                sprite->source = source.source;
                sprite->color = {
                    source.color[0], source.color[1], source.color[2], source.color[3]
                };
                sprite->uv = {
                    source.uv[0], source.uv[1], source.uv[2], source.uv[3]
                };
                sprite->filter = source.filter == "nearest"
                    ? SpriteProp::Filter::Nearest
                    : SpriteProp::Filter::Linear;
                sprite->flipX = source.flipX;
                sprite->flipY = source.flipY;
            }
        }
        if(data->props.svg.has_value()){
            if(SvgProp* svg = dynamic_cast<SvgProp*>(preview)){
                const SvgPropData& source = *data->props.svg;
                svg->source = source.source;
                svg->color = {
                    source.color[0], source.color[1], source.color[2], source.color[3]
                };
            }
        }
        if(data->props.video.has_value()){
            if(VideoProp* video = dynamic_cast<VideoProp*>(preview)){
                const VideoPropData& source = *data->props.video;
                video->source = source.source;
                video->loop = source.loop;
                video->autoplay = source.autoplay;
                video->speed = source.speed;
                video->opacity = source.opacity;
                video->fit = source.fit == "stretch"
                    ? VideoProp::Fit::Stretch
                    : (source.fit == "cover"
                        ? VideoProp::Fit::Cover
                        : VideoProp::Fit::Contain);
            }
        }
        if(data->props.particleSystem2D.has_value()){
            if(ParticleSystem2DProp* particles =
                   dynamic_cast<ParticleSystem2DProp*>(preview)){
                const ParticleSystem2DPropData& source =
                    *data->props.particleSystem2D;
                particles->texture = source.texture;
                particles->maxParticles = source.maxParticles;
                particles->duration = source.duration;
                particles->loop = source.loop;
                particles->autoplay = source.autoplay;
                particles->emissionRate = source.emissionRate;
                particles->burstCount = source.burstCount;
                particles->lifetime = {source.lifetime[0], source.lifetime[1]};
                particles->startSpeed = {source.startSpeed[0], source.startSpeed[1]};
                particles->startSize = {source.startSize[0], source.startSize[1]};
                particles->startColor = {
                    source.startColor[0], source.startColor[1],
                    source.startColor[2], source.startColor[3]
                };
                particles->endColor = {
                    source.endColor[0], source.endColor[1],
                    source.endColor[2], source.endColor[3]
                };
                particles->gravity = {source.gravity[0], source.gravity[1]};
                particles->shape = source.shape == "circle"
                    ? ParticleSystem2DProp::Shape::Circle
                    : (source.shape == "rect"
                        ? ParticleSystem2DProp::Shape::Rect
                        : ParticleSystem2DProp::Shape::Point);
                particles->shapeSize = {source.shapeSize[0], source.shapeSize[1]};
                particles->simulateInWorldSpace = source.simulateInWorldSpace;
                particles->blendMode = source.blendMode == "additive"
                    ? ParticleSystem2DProp::BlendMode::Additive
                    : ParticleSystem2DProp::BlendMode::Alpha;
                particles->seed = source.seed;
            }
        }
    }

    for(BasicObject2D* canvas : viewportCanvases_){
        canvas->transform2D.position = {x, y, 0.0};
        canvas->transform2D.width = width;
        canvas->transform2D.height = height;
    }

}

} // namespace editor
