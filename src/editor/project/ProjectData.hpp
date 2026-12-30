#ifndef EDITOR_PROJECT_PROJECTDATA_HPP
#define EDITOR_PROJECT_PROJECTDATA_HPP

#include <engine/audio/AudioGraph.hpp>
#include <engine/EngineProperties.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace editor {

inline constexpr int kProjectFormatVersion = 2;
inline constexpr int kLegacyProjectFormatVersion = 1;
inline constexpr int kEngineStateFormatVersion = 1;
inline constexpr const char* kProjectDataFormat = "engineg.data";
inline constexpr const char* kEngineStateFormat = "engineg.engine";

struct WindowData {
    int width = 1600;
    int height = 900;
    std::string title = "Demo";
};

struct EngineWindowData {
    std::optional<int> x;
    std::optional<int> y;
    int width = 1600;
    int height = 900;
    std::string title = "Demo";
    bool resizable = true;
};

struct EngineGraphicsData {
    EngineWindowData window;
};

struct EngineAudioData {
    double masterVolume = 0.85;
    bool muted = false;
};

struct EngineLogicData {
    double frameRate = kEngineLogicFrameRateDefault;
};

struct EngineData {
    EngineGraphicsData graphics;
    EngineAudioData audio;
    EngineLogicData logic;
};

// Contents of <Project>/data.json.
struct ProjectData {
    std::string format = kProjectDataFormat;
    int version = kProjectFormatVersion;
    std::string name = "Demo";
    std::string target = "Demo";
    // Canonical engine defaults (data.json.engine).
    EngineData engine;
    // Legacy v1 window view kept for source compatibility. The canonical
    // window lives in engine.graphics.window; ProjectJson resolves edits made
    // through either view (see resolveProjectWindow()).
    WindowData window;
    // Values mirrored at the last parse/save; used to detect which of the two
    // views was edited.
    WindowData legacyWindowMirror;
};

inline bool sameWindowData(const WindowData& left, const WindowData& right){
    return left.width == right.width &&
        left.height == right.height &&
        left.title == right.title;
}

inline WindowData mirrorWindowData(const EngineWindowData& window){
    WindowData legacy;
    legacy.width = window.width;
    legacy.height = window.height;
    legacy.title = window.title;
    return legacy;
}

// Resolves legacy data.window edits against the canonical
// engine.graphics.window and fills both views. New code should edit
// engine.graphics.window directly.
inline void resolveProjectWindow(
    const ProjectData& data,
    EngineWindowData& canonical,
    WindowData& legacyMirror
){
    const WindowData canonicalView = mirrorWindowData(data.engine.graphics.window);
    const bool legacyEdited = !sameWindowData(data.window, data.legacyWindowMirror);
    const bool canonicalEdited = !sameWindowData(canonicalView, data.legacyWindowMirror);
    canonical = data.engine.graphics.window;
    if(legacyEdited && !canonicalEdited){
        canonical.width = data.window.width;
        canonical.height = data.window.height;
        canonical.title = data.window.title;
    }
    legacyMirror = mirrorWindowData(canonical);
}

inline void normalizeProjectData(ProjectData& data){
    EngineWindowData canonical;
    WindowData mirror;
    resolveProjectWindow(data, canonical, mirror);
    data.engine.graphics.window = canonical;
    data.window = mirror;
    data.legacyWindowMirror = mirror;
    data.version = kProjectFormatVersion;
}

// A GraphicPipe definition. Bindings live on camera/Canvas props. Image pipes
// carry a runtime image whose size follows the connected canvas; there is no
// fixed per-pipe resolution.
struct PipeData {
    int id = 0;
};

// Explicit pipe carrying one integer property value from an output port (for
// example a canvas's actual width) to an input port (for example a camera's
// target width). Image pipes keep their GraphicPipe resource and camera/canvas
// bindings above; property pipes are first-class typed links stored here.
struct PropertyPipeData {
    int id = 0;
    int sourceObject = 0;
    std::string sourcePort;
    int targetObject = 0;
    std::string targetPort;
};

// Pipeline-only nodes (tools and fixed inputs). Their ids are negative so they
// can share the node-id namespace with positive object ids in typed links.
enum class PipelineToolKind {
    Invert,
    Blend,
    Split,
    Copy,
    Color,
    Value,
    Image
};

inline const char* pipelineToolKindName(PipelineToolKind kind){
    switch(kind){
        case PipelineToolKind::Invert: return "invert";
        case PipelineToolKind::Blend: return "blend";
        case PipelineToolKind::Split: return "split";
        case PipelineToolKind::Copy: return "copy";
        case PipelineToolKind::Color: return "color";
        case PipelineToolKind::Value: return "value";
        case PipelineToolKind::Image: return "image";
    }
    return "invert";
}

inline bool parsePipelineToolKind(
    const std::string& text,
    PipelineToolKind& kind
){
    if(text == "invert"){ kind = PipelineToolKind::Invert; return true; }
    if(text == "blend"){ kind = PipelineToolKind::Blend; return true; }
    if(text == "split"){ kind = PipelineToolKind::Split; return true; }
    if(text == "copy"){ kind = PipelineToolKind::Copy; return true; }
    if(text == "color"){ kind = PipelineToolKind::Color; return true; }
    if(text == "value"){ kind = PipelineToolKind::Value; return true; }
    if(text == "image"){ kind = PipelineToolKind::Image; return true; }
    return false;
}

struct PipelineToolData {
    int id = 0;
    PipelineToolKind kind = PipelineToolKind::Invert;
    float factor = 0.5f;
    std::array<double, 4> color = {1.0, 1.0, 1.0, 1.0};
    int value = 720;
    std::string image;
};

// A typed link that involves at least one pipeline-only node. sourceNode and
// targetNode are object ids (positive) or pipeline tool ids (negative).
struct PipelineLinkData {
    int id = 0;
    int sourceNode = 0;
    std::string sourcePort;
    int targetNode = 0;
    std::string targetPort;
    bool image = true;
};

// Project-side audio pipeline nodes and links, mirroring pipeline tools/links
// for the image pipeline. Object component nodes are derived from audio props;
// negative tool ids are processing nodes and -1/-2 are the channel outputs.
struct AudioEqPointData {
    double frequency = 1000.0;
    double gainDb = 0.0;
};

struct AudioToolData {
    int id = 0;
    AudioEffectConfig effect;
    // Freehand/control-point EQ curve for equalizer tools. The runtime uses the
    // fitted four-band OpenAL EFX equalizer parameters stored in `effect`.
    std::vector<AudioEqPointData> eqCurve;
};

struct AudioLinkData {
    int sourceNode = 0;
    int targetNode = 0;
    // Audio graph ports: normal outputs use "out"; Copy nodes expose "out1"
    // and "out2". Inputs use "in". Each output port may carry one link.
    std::string sourcePort = "out";
    std::string targetPort = "in";
};

// Contents of <Project>/Objects/engine.json.
struct EngineStateData {
    std::string format = kEngineStateFormat;
    int version = kEngineStateFormatVersion;
    int world3D = 0;
    int ui2D = 0;
    std::vector<PipeData> pipes;
    std::vector<PropertyPipeData> propertyPipes;
    std::vector<PipelineToolData> pipelineTools;
    std::vector<PipelineLinkData> pipelineLinks;
    std::vector<AudioToolData> audioTools;
    std::vector<AudioLinkData> audioLinks;
    // Global audio settings (sample rate, voice limit, acoustics, Doppler).
    // Stored in engine.json like the audio graph; there is no separate asset.
    AudioPipeline audioPipeline = AudioPipeline::builtinDefault();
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

enum class SkyboxMode {
    SolidColor = 0,
    Cubemap = 1,
    Shader = 2
};

inline const char* skyboxModeName(SkyboxMode mode){
    switch(mode){
        case SkyboxMode::SolidColor: return "solidColor";
        case SkyboxMode::Cubemap: return "cubemap";
        case SkyboxMode::Shader: return "shader";
    }
    return "solidColor";
}

inline bool parseSkyboxMode(const std::string& value, SkyboxMode& mode){
    if(value == "solidColor"){
        mode = SkyboxMode::SolidColor;
        return true;
    }
    if(value == "cubemap"){
        mode = SkyboxMode::Cubemap;
        return true;
    }
    if(value == "shader"){
        mode = SkyboxMode::Shader;
        return true;
    }
    return false;
}

struct CameraPropData {
    double fov = 1.0471975511965976;
    double nearPlane = 0.1;
    double farPlane = 1000.0;
    bool rayTracing = false;
    int rayTracingSupersampling = 1;
    // Relative to Assets/Shaders. Empty selects the engine's built-in
    // ray-tracing shader.
    std::string raytracingShader;

    SkyboxMode skyboxMode = SkyboxMode::SolidColor;
    // Relative to Assets/Skyboxes. A cubemap or shader definition JSON.
    std::string skybox;
    // Passed unchanged to the skybox shader; units are user-defined.
    std::int32_t skyboxTime = 0;
    std::int32_t skyboxVariant = 0;
    // Always the base camera background; alpha 0 is transparent.
    std::array<double, 4> clearColor = {0.0, 0.0, 0.0, 0.0};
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

struct TextPropData {
    std::string text = "Text";
    std::string font;
    // Typographic points for 2D text (1pt = 96/72 logical pixels).
    double fontSize = 24.0;
    std::array<double, 4> color = {1.0, 1.0, 1.0, 1.0};
    // "left", "center" or "right".
    std::string hAlign = "left";
    // "top", "middle" or "bottom".
    std::string vAlign = "top";
    double lineSpacing = 1.2;
    double maxWidth = 0.0;
};

struct Text3DPropData {
    std::string text = "Text";
    std::string font;
    // Fixed typographic point size used for 3D text layout and wrapping.
    double fontSize = 24.0;
    std::array<double, 4> color = {1.0, 1.0, 1.0, 1.0};
    std::string hAlign = "left";
    std::string vAlign = "top";
    double lineSpacing = 1.2;
    double maxWidth = 0.0;
    bool billboard = false;
};

struct SpritePropData {
    std::string source;
    std::array<double, 4> color = {1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> uv = {0.0, 0.0, 1.0, 1.0};
    // "linear" or "nearest".
    std::string filter = "linear";
    bool flipX = false;
    bool flipY = false;
};

struct SvgPropData {
    std::string source;
    std::array<double, 4> color = {1.0, 1.0, 1.0, 1.0};
};

struct VideoPropData {
    std::string source;
    bool loop = true;
    bool autoplay = true;
    double speed = 1.0;
    double opacity = 1.0;
    // "stretch", "contain" or "cover".
    std::string fit = "contain";
};

// Shared by the 3D and 2D particle systems; gravity and shapeSize are
// interpreted in the owning world's units.
struct ParticleSystemPropData {
    std::string texture;
    int maxParticles = 256;
    double duration = 1.0;
    bool loop = true;
    bool autoplay = true;
    double emissionRate = 20.0;
    int burstCount = 0;
    std::array<double, 2> lifetime = {0.5, 1.0};
    std::array<double, 2> startSpeed = {0.5, 1.5};
    std::array<double, 2> startSize = {0.05, 0.1};
    std::array<double, 4> startColor = {1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> endColor = {1.0, 1.0, 1.0, 0.0};
    std::array<double, 3> gravity = {0.0, 0.0, 0.0};
    // 3D: "point", "sphere" or "box".
    std::string shape = "point";
    std::array<double, 3> shapeSize = {0.0, 0.0, 0.0};
    bool simulateInWorldSpace = true;
    // "alpha" or "additive".
    std::string blendMode = "alpha";
    int seed = 0;
};

struct ParticleSystem2DPropData {
    std::string texture;
    int maxParticles = 256;
    double duration = 1.0;
    bool loop = true;
    bool autoplay = true;
    double emissionRate = 20.0;
    int burstCount = 0;
    std::array<double, 2> lifetime = {0.5, 1.0};
    std::array<double, 2> startSpeed = {0.05, 0.15};
    std::array<double, 2> startSize = {0.01, 0.02};
    std::array<double, 4> startColor = {1.0, 1.0, 1.0, 1.0};
    std::array<double, 4> endColor = {1.0, 1.0, 1.0, 0.0};
    std::array<double, 2> gravity = {0.0, 0.0};
    // 2D: "point", "circle" or "rect".
    std::string shape = "point";
    std::array<double, 2> shapeSize = {0.0, 0.0};
    bool simulateInWorldSpace = true;
    // "alpha" or "additive".
    std::string blendMode = "alpha";
    int seed = 0;
};

struct CanvasPropData {
    int pipe = 0;
};

struct AudioEmitterPropData {
    std::string clip;
    bool autoplay = true;
    bool loop = true;
    float volume = 1.0f;
    float pitch = 1.0f;
    // "inverse", "linear" or "exponential".
    std::string attenuationModel = "inverse";
    float minDistance = 1.0f;
    float maxDistance = 100.0f;
    float rolloff = 1.0f;
    float innerAngle = 360.0f;
    float outerAngle = 360.0f;
    float outerGain = 1.0f;
    float doppler = 1.0f;
    bool occlusion = true;
    bool reflections = true;
};

struct AudioSource2DPropData {
    std::string clip;
    bool autoplay = true;
    bool loop = true;
    float volume = 1.0f;
    float pitch = 1.0f;
    float pan = 0.0f;
};

struct AcousticPropData {
    bool enabled = true;
    // "auto", "mesh" or "box".
    std::string geometry = "auto";
    std::array<double, 3> absorption = {0.15, 0.15, 0.15};
    std::array<double, 3> transmission = {0.0, 0.0, 0.0};
    double scattering = 0.2;
};

struct RecorderPropData {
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
    std::optional<TextPropData> text;
    std::optional<Text3DPropData> text3D;
    std::optional<SpritePropData> sprite;
    std::optional<SvgPropData> svg;
    std::optional<VideoPropData> video;
    std::optional<ParticleSystemPropData> particleSystem;
    std::optional<ParticleSystem2DPropData> particleSystem2D;
    std::optional<CanvasPropData> canvas;
    std::optional<AudioEmitterPropData> audioEmitter;
    std::optional<AudioSource2DPropData> audioSource2D;
    std::optional<AcousticPropData> acoustic;
    std::optional<RecorderPropData> recorder;
};

// Contents of <Project>/Objects/<id>.json.
struct ObjectData {
    int id = 0;
    std::string name;
    std::string className;
    World world = World::ThreeD;
    int parent = 0;
    std::vector<int> children;
    // Built-in flag stored on the object base class. Not a removable prop.
    bool hidden = false;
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
