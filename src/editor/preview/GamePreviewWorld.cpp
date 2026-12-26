#include "preview/GamePreviewWorld.hpp"
#include "editor/Strings.hpp"

#include <engine/objects/Canvas.hpp>
#include <engine/objects/properties/AnimatorProp.hpp>
#include <engine/objects/properties/Camera.hpp>
#include <engine/objects/properties/GraphicPipeInput.hpp>
#include <engine/objects/properties/Light.hpp>
#include <engine/objects/properties/Mesh.hpp>
#include <engine/objects/properties/Rect2D.hpp>
#include <engine/objects/properties/Shader.hpp>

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

        std::unique_ptr<BasicObject> preview;
        if(hasCamera){
            if(hasMesh && hasLight){
                preview = std::make_unique<GameCameraMeshLight3D>();
            }else if(hasMesh){
                preview = std::make_unique<GameCameraMesh3D>();
            }else if(hasLight){
                preview = std::make_unique<GameCameraLight3D>();
            }else{
                preview = std::make_unique<GameCamera3D>();
            }
        }else if(hasMesh && hasAnimator && hasLight){
            preview = std::make_unique<GameSkinnedMeshLight3D>();
        }else if(hasMesh && hasAnimator){
            preview = std::make_unique<GameSkinnedMesh3D>();
        }else if(hasMesh && hasLight){
            preview = std::make_unique<GameMeshLight3D>();
        }else if(hasMesh){
            preview = std::make_unique<GameMesh3D>();
        }else if(hasLight){
            preview = std::make_unique<GameLight3D>();
        }else{
            preview = std::make_unique<GameGroup3D>();
        }

        BasicObject* raw = preview.get();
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
        std::unique_ptr<BasicObject2D> preview;
        if(hasRect && hasCanvas){
            preview = std::make_unique<GameRectCanvas2D>();
        }else if(hasRect){
            preview = std::make_unique<GameRect2D>();
        }else if(hasCanvas){
            preview = std::make_unique<GameCanvas2D>();
        }else{
            preview = std::make_unique<GameGroup2D>();
        }

        BasicObject2D* raw = preview.get();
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
        if(data->props.rect.has_value()){
            if(Rect2DProp* rect = dynamic_cast<Rect2DProp*>(preview)){
                const Rect2DPropData& source = *data->props.rect;
                rect->color = {
                    source.color[0], source.color[1], source.color[2], source.color[3]
                };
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
