#ifndef EDITOR_PROJECT_PROJECTDATA_HPP
#define EDITOR_PROJECT_PROJECTDATA_HPP

#include <array>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace editor {

inline constexpr int kProjectFormatVersion = 1;
inline constexpr const char* kProjectDataFormat = "engineg.data";
inline constexpr const char* kEngineStateFormat = "engineg.engine";

struct WindowData {
    int width = 1600;
    int height = 900;
    std::string title = "Demo";
};

// Contents of <Project>/data.json.
struct ProjectData {
    std::string format = kProjectDataFormat;
    int version = kProjectFormatVersion;
    std::string name = "Demo";
    std::string target = "Demo";
    WindowData window;
};

// A GraphicPipe definition. Bindings live on camera/Canvas props.
struct PipeData {
    int id = 0;
    int imageWidth = 1280;
    int imageHeight = 720;
};

// Contents of <Project>/Objects/engine.json.
struct EngineStateData {
    std::string format = kEngineStateFormat;
    int version = kProjectFormatVersion;
    int world3D = 0;
    int ui2D = 0;
    std::vector<PipeData> pipes;
};

enum class World {
    ThreeD,
    TwoD
};

inline const char* worldName(World world){
    return world == World::ThreeD ? "3d" : "2d";
}

struct TransformData {
    std::array<double, 3> translate = {0.0, 0.0, 0.0};
    // Quaternion in (x, y, z, w) order.
    std::array<double, 4> rotate = {0.0, 0.0, 0.0, 1.0};
    std::array<double, 3> scale = {1.0, 1.0, 1.0};
};

struct Transform2DData {
    std::array<double, 3> position = {0.0, 0.0, 0.0};
    double width = 1.0;
    double height = 1.0;
};

struct MeshPropData {
    std::string source;
    std::array<double, 3> color = {1.0, 1.0, 1.0};
};

struct ShaderPropData {
    std::string config;
};

struct CameraPropData {
    double fov = 1.0471975511965976;
    double nearPlane = 0.1;
    double farPlane = 1000.0;
    bool rayTracing = false;
    int rayTracingSupersampling = 1;
};

struct LightPropData {
    std::string type = "directional";
    std::array<double, 3> color = {1.0, 1.0, 1.0};
    double intensity = 1.0;
    double range = 10.0;
};

struct GraphicPipeInputPropData {
    int pipe = 0;
};

struct AnimatorPropData {
    std::string clip;
    float speed = 1.0f;
    bool loop = true;
    bool autoplay = true;
};

struct Rect2DPropData {
    std::array<double, 4> color = {1.0, 1.0, 1.0, 1.0};
};

struct CanvasPropData {
    int pipe = 0;
};

// Every property is optional; the set of present properties defines what the
// object can do. A world only permits its own subset (enforced by validation).
struct PropsData {
    std::optional<MeshPropData> mesh;
    std::optional<ShaderPropData> shader;
    std::optional<CameraPropData> camera;
    std::optional<LightPropData> light;
    std::optional<GraphicPipeInputPropData> graphicPipeInput;
    std::optional<AnimatorPropData> animator;
    std::optional<Rect2DPropData> rect;
    std::optional<CanvasPropData> canvas;
};

// Contents of <Project>/Objects/<id>.json.
struct ObjectData {
    int id = 0;
    std::string name;
    std::string className;
    World world = World::ThreeD;
    int parent = 0;
    std::vector<int> children;
    std::optional<TransformData> transform;
    std::optional<Transform2DData> transform2D;
    PropsData props;
    std::vector<std::string> behaviors;
};

// In-memory project truth. The same structs are used by the editor UI, the
// command layer and the generator.
struct Project {
    ProjectData data;
    EngineStateData engine;
    std::map<int, ObjectData> objects;

    // IDs are never reused while the session is open. On load it becomes
    // max(existing id) + 1.
    int nextObjectId = 1;

    int allocateObjectId(){
        return nextObjectId++;
    }

    void refreshNextObjectId(){
        int highest = 0;
        for(const auto& entry : objects){
            if(entry.first > highest){
                highest = entry.first;
            }
        }
        nextObjectId = highest + 1;
    }

    ObjectData* findObject(int id){
        auto it = objects.find(id);
        return it == objects.end() ? nullptr : &it->second;
    }

    const ObjectData* findObject(int id) const{
        auto it = objects.find(id);
        return it == objects.end() ? nullptr : &it->second;
    }

    ObjectData& addObject(ObjectData object){
        if(object.id <= 0){
            object.id = allocateObjectId();
        }
        const int id = object.id;
        objects[id] = std::move(object);
        if(id >= nextObjectId){
            nextObjectId = id + 1;
        }
        return objects[id];
    }

    PipeData* findPipe(int id){
        for(PipeData& pipe : engine.pipes){
            if(pipe.id == id){
                return &pipe;
            }
        }
        return nullptr;
    }

    const PipeData* findPipe(int id) const{
        for(const PipeData& pipe : engine.pipes){
            if(pipe.id == id){
                return &pipe;
            }
        }
        return nullptr;
    }
};

// Creates an empty object with identity transform fields for its world.
ObjectData makeObjectData(
    int id,
    World world,
    const std::string& className,
    const std::string& name
);

// Creates the minimal valid project: both roots and no pipes. The caller is
// expected to validate data (name/target/window) before writing it.
Project makeNewProject(const ProjectData& data);

} // namespace editor

#endif
