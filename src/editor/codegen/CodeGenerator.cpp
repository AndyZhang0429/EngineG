#include "editor/codegen/CodeGenerator.hpp"

#include "editor/pipeline/PipelineModel.hpp"
#include "editor/project/ProjectValidation.hpp"
#include "editor/Strings.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace editor {

namespace {

namespace fs = std::filesystem;

struct BehaviorInfo {
    std::string includePath;
    std::string className;
};

std::string cppString(const std::string& value){
    std::string result = "\"";
    for(const char character : value){
        switch(character){
            case '\\':
                result += "\\\\";
                break;
            case '"':
                result += "\\\"";
                break;
            case '\n':
                result += "\\n";
                break;
            case '\r':
                result += "\\r";
                break;
            case '\t':
                result += "\\t";
                break;
            default:
                result += character;
                break;
        }
    }
    result += '"';
    return result;
}

std::string num(double value){
    std::ostringstream stream;
    stream << std::setprecision(17) << value;
    return stream.str();
}

std::string int32Literal(std::int32_t value){
    if(value == std::numeric_limits<std::int32_t>::min()){
        return "(-2147483647 - 1)";
    }
    return std::to_string(static_cast<long long>(value));
}

const char* skyboxModeEnumerator(SkyboxMode mode){
    switch(mode){
        case SkyboxMode::SolidColor: return "SkyboxMode::SolidColor";
        case SkyboxMode::Cubemap: return "SkyboxMode::Cubemap";
        case SkyboxMode::Shader: return "SkyboxMode::Shader";
    }
    return "SkyboxMode::SolidColor";
}

std::string floatLiteral(float value){
    // Use the shortest decimal that still round-trips to the same float so
    // generated defaults stay readable (0.85f instead of 0.850000024f).
    for(int precision : {7, 8, 9}){
        std::ostringstream stream;
        stream << std::setprecision(precision) << value;
        std::string result = stream.str();
        if(result.find('.') == std::string::npos &&
           result.find('e') == std::string::npos &&
           result.find('E') == std::string::npos){
            result += ".0";
        }
        const float parsed = std::strtof(result.c_str(), nullptr);
        if(parsed == value){
            return result + "f";
        }
    }
    std::ostringstream stream;
    stream << std::setprecision(9) << value << "f";
    return stream.str();
}

std::string doubleLiteral(double value){
    std::ostringstream stream;
    stream << std::setprecision(17) << value;
    std::string result = stream.str();
    if(result.find('.') == std::string::npos &&
       result.find('e') == std::string::npos &&
       result.find('E') == std::string::npos){
        result += ".0";
    }
    return result;
}

const char* mappingNodeKindName(PipelineToolKind kind){
    switch(kind){
        case PipelineToolKind::Invert: return "PipelineMappingNodeKind::Invert";
        case PipelineToolKind::Blend: return "PipelineMappingNodeKind::Blend";
        case PipelineToolKind::Split: return "PipelineMappingNodeKind::Split";
        case PipelineToolKind::Copy: return "PipelineMappingNodeKind::Copy";
        case PipelineToolKind::Color: return "PipelineMappingNodeKind::ColorSource";
        case PipelineToolKind::Value: return "PipelineMappingNodeKind::ValueSource";
        case PipelineToolKind::Image: return "PipelineMappingNodeKind::ImageSource";
    }
    return "PipelineMappingNodeKind::Invert";
}

std::string lowerFirst(std::string value){
    if(!value.empty() && value[0] >= 'A' && value[0] <= 'Z'){
        value[0] = static_cast<char>(value[0] - 'A' + 'a');
    }
    return value;
}

bool endsWith(const std::string& value, const std::string& suffix){
    return value.size() >= suffix.size() &&
           value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

BehaviorInfo behaviorInfo(const std::string& raw){
    BehaviorInfo info;
    info.includePath = endsWith(raw, ".hpp") ? raw : raw + ".hpp";
    info.className = fs::path(info.includePath).stem().string();
    return info;
}

std::string classBaseName(const ObjectData& object, bool root2D){
    if(object.world == World::ThreeD){
        return "BasicObject";
    }
    return root2D ? "Root2D" : "BasicObject2D";
}

std::string propBaseName(const std::string& key){
    if(key == "mesh") return "MeshProp";
    if(key == "shader") return "ShaderProp";
    if(key == "camera") return "CameraProp";
    if(key == "light") return "LightProp";
    if(key == "graphicPipeInput") return "GraphicPipeInputProp";
    if(key == "animator") return "AnimatorProp";
    if(key == "rect") return "Rect2DProp";
    if(key == "text") return "TextProp";
    if(key == "text3D") return "Text3DProp";
    if(key == "sprite") return "SpriteProp";
    if(key == "svg") return "SvgProp";
    if(key == "video") return "VideoProp";
    if(key == "particleSystem") return "ParticleSystemProp";
    if(key == "particleSystem2D") return "ParticleSystem2DProp";
    if(key == "canvas") return "CanvasProp";
    if(key == "audioEmitter") return "AudioEmitterProp";
    if(key == "audioSource2D") return "AudioSource2DProp";
    if(key == "acoustic") return "AcousticProp";
    if(key == "recorder") return "RecorderProp";
    return {};
}

std::string propHeader(const std::string& key){
    if(key == "mesh") return "<engine/objects/properties/Mesh.hpp>";
    if(key == "shader") return "<engine/objects/properties/Shader.hpp>";
    if(key == "camera") return "<engine/objects/properties/Camera.hpp>";
    if(key == "light") return "<engine/objects/properties/Light.hpp>";
    if(key == "graphicPipeInput") return "<engine/objects/properties/GraphicPipeInput.hpp>";
    if(key == "animator") return "<engine/objects/properties/AnimatorProp.hpp>";
    if(key == "rect") return "<engine/objects/properties/Rect2D.hpp>";
    if(key == "text") return "<engine/objects/properties/TextProp.hpp>";
    if(key == "text3D") return "<engine/objects/properties/Text3DProp.hpp>";
    if(key == "sprite") return "<engine/objects/properties/SpriteProp.hpp>";
    if(key == "svg") return "<engine/objects/properties/SvgProp.hpp>";
    if(key == "video") return "<engine/objects/properties/VideoProp.hpp>";
    if(key == "particleSystem") return "<engine/objects/properties/ParticleSystemProp.hpp>";
    if(key == "particleSystem2D") return "<engine/objects/properties/ParticleSystem2DProp.hpp>";
    if(key == "canvas") return "<engine/objects/Canvas.hpp>";
    if(key == "audioEmitter") return "<engine/objects/properties/AudioEmitterProp.hpp>";
    if(key == "audioSource2D") return "<engine/objects/properties/AudioSource2DProp.hpp>";
    if(key == "acoustic") return "<engine/objects/properties/AcousticProp.hpp>";
    if(key == "recorder") return "<engine/objects/properties/RecorderProp.hpp>";
    return {};
}

std::vector<std::string> propKeys(const ObjectData& object){
    std::vector<std::string> keys;
    if(object.props.mesh.has_value()) keys.push_back("mesh");
    if(object.props.shader.has_value()) keys.push_back("shader");
    if(object.props.camera.has_value()) keys.push_back("camera");
    if(object.props.light.has_value()) keys.push_back("light");
    if(object.props.graphicPipeInput.has_value()) keys.push_back("graphicPipeInput");
    if(object.props.animator.has_value()) keys.push_back("animator");
    if(object.props.rect.has_value()) keys.push_back("rect");
    if(object.props.text.has_value()) keys.push_back("text");
    if(object.props.text3D.has_value()) keys.push_back("text3D");
    if(object.props.sprite.has_value()) keys.push_back("sprite");
    if(object.props.svg.has_value()) keys.push_back("svg");
    if(object.props.video.has_value()) keys.push_back("video");
    if(object.props.particleSystem.has_value()) keys.push_back("particleSystem");
    if(object.props.particleSystem2D.has_value()) keys.push_back("particleSystem2D");
    if(object.props.canvas.has_value()) keys.push_back("canvas");
    if(object.props.audioEmitter.has_value()) keys.push_back("audioEmitter");
    if(object.props.audioSource2D.has_value()) keys.push_back("audioSource2D");
    if(object.props.acoustic.has_value()) keys.push_back("acoustic");
    if(object.props.recorder.has_value()) keys.push_back("recorder");
    return keys;
}

const char* attenuationModelEnumerator(const std::string& model){
    if(model == "linear") return "AudioEmitterProp::AttenuationModel::Linear";
    if(model == "exponential") return "AudioEmitterProp::AttenuationModel::Exponential";
    return "AudioEmitterProp::AttenuationModel::Inverse";
}

std::vector<const ObjectData*> depthFirstOrder(
    const Project& project,
    int rootId,
    const std::vector<const ObjectData*>& normalized
){
    (void)normalized;
    std::vector<const ObjectData*> ordered;
    std::unordered_set<int> visited;

    const auto visit = [&](auto&& self, int id) -> void {
        const ObjectData* object = project.findObject(id);
        if(object == nullptr || !visited.insert(id).second){
            return;
        }
        ordered.push_back(object);
        for(const int childId : object->children){
            self(self, childId);
        }
    };

    if(project.findObject(rootId) != nullptr){
        visit(visit, rootId);
    }

    return ordered;
}

std::string fileHeader(const ObjectData* source){
    std::ostringstream stream;
    stream << "// AUTO-GENERATED by engineg_codegen. DO NOT EDIT.\n";
    if(source != nullptr){
        stream << "// Source: Objects/" << source->id << ".json\n";
    }
    stream << "\n";
    return stream.str();
}

std::string generateClassHeader(
    const Project& project,
    const ObjectData& object,
    bool root2D
){
    (void)project;
    std::ostringstream out;
    out << fileHeader(&object);
    out << "#pragma once\n\n";

    const std::string base = classBaseName(object, root2D);
    if(object.world == World::ThreeD){
        out << "#include <engine/objects/BasicObject.hpp>\n";
    }else{
        out << "#include <engine/objects/BasicObject2D.hpp>\n";
        if(root2D){
            out << "#include <engine/objects/Canvas.hpp>\n";
        }
    }

    for(const std::string& key : propKeys(object)){
        out << "#include " << propHeader(key) << "\n";
    }

    std::vector<BehaviorInfo> behaviors;
    for(const std::string& raw : object.behaviors){
        const BehaviorInfo info = behaviorInfo(raw);
        if(std::none_of(
               behaviors.begin(),
               behaviors.end(),
               [&info](const BehaviorInfo& existing){
                   return existing.includePath == info.includePath;
               })){
            behaviors.push_back(info);
        }
    }
    for(const BehaviorInfo& info : behaviors){
        out << "#include " << cppString(info.includePath) << "\n";
    }
    out << "\n";

    out << "class " << object.className << " final :\n";
    out << "    public " << base;
    for(const std::string& key : propKeys(object)){
        out << ",\n    registerProperty(" << propBaseName(key) << ")";
    }
    for(const BehaviorInfo& info : behaviors){
        out << ",\n    registerProperty(" << info.className << ")";
    }
    out << "\n{\n";
    out << "public:\n";
    if(!behaviors.empty()){
        out << "    using " << base << "::onUpdate;\n";
        out << "    using " << base << "::onReversedUpdate;\n";
        out << "    using " << base << "::onRender;\n";
        out << "    using " << base << "::onReversedRender;\n\n";
    }
    out << "    " << object.className << "();\n";
    if(!behaviors.empty()){
        out << "    ~" << object.className << "() override;\n";
    }
    out << "};\n";
    return out.str();
}

std::string generateClassSource(
    const Project& project,
    const ObjectData& object,
    bool root2D
){
    (void)project;
    (void)root2D;
    std::ostringstream out;
    out << fileHeader(&object);
    out << "#include " << cppString(object.className + ".hpp") << "\n\n";

    out << object.className << "::" << object.className << "(){\n";
    out << "    hidden = " << (object.hidden ? "true" : "false") << ";\n";

    if(object.world == World::ThreeD && object.transform.has_value()){
        const TransformData& transform = *object.transform;
        out << "    transform.translate = {"
            << num(transform.translate[0]) << ", "
            << num(transform.translate[1]) << ", "
            << num(transform.translate[2]) << "};\n";
        out << "    transform.rotate = {"
            << num(transform.rotate[0]) << ", "
            << num(transform.rotate[1]) << ", "
            << num(transform.rotate[2]) << ", "
            << num(transform.rotate[3]) << "};\n";
        out << "    transform.scale = {"
            << num(transform.scale[0]) << ", "
            << num(transform.scale[1]) << ", "
            << num(transform.scale[2]) << "};\n";
    }

    if(object.world == World::TwoD && object.transform2D.has_value()){
        const Transform2DData& transform = *object.transform2D;
        out << "    transform2D.position = {"
            << num(transform.position[0]) << ", "
            << num(transform.position[1]) << ", "
            << num(transform.position[2]) << "};\n";
        out << "    transform2D.width = " << num(transform.width) << ";\n";
        out << "    transform2D.height = " << num(transform.height) << ";\n";
    }

    if(object.props.mesh.has_value()){
        const MeshPropData& mesh = *object.props.mesh;
        out << "\n";
        out << "    mesh.sourcePath = " << cppString(mesh.source) << ";\n";
        if(!mesh.source.empty()){
            out << "    mesh.loadModel(mesh.sourcePath);\n";
        }
        out << "    mesh.color = {"
            << num(mesh.color[0]) << ", "
            << num(mesh.color[1]) << ", "
            << num(mesh.color[2]) << "};\n";
    }

    if(object.props.shader.has_value()){
        out << "\n";
        out << "    shader.configFile = "
            << cppString(object.props.shader->config) << ";\n";
    }

    if(object.props.camera.has_value()){
        const CameraPropData& camera = *object.props.camera;
        out << "\n";
        out << "    camera.fov = " << num(camera.fov) << ";\n";
        out << "    camera.nearPlane = " << num(camera.nearPlane) << ";\n";
        out << "    camera.farPlane = " << num(camera.farPlane) << ";\n";
        out << "    camera.rayTracing = " << (camera.rayTracing ? "true" : "false") << ";\n";
        out << "    camera.rayTracingSupersampling = "
            << camera.rayTracingSupersampling << ";\n";
        out << "    camera.skyboxMode = "
            << skyboxModeEnumerator(camera.skyboxMode) << ";\n";
        if(!camera.skybox.empty()){
            out << "    camera.skybox = " << cppString(camera.skybox) << ";\n";
        }
        out << "    camera.skyboxTime = "
            << int32Literal(camera.skyboxTime) << ";\n";
        out << "    camera.skyboxVariant = "
            << int32Literal(camera.skyboxVariant) << ";\n";
        out << "    camera.clearColor = Vec4{"
            << num(camera.clearColor[0]) << ", "
            << num(camera.clearColor[1]) << ", "
            << num(camera.clearColor[2]) << ", "
            << num(camera.clearColor[3]) << "};\n";
        if(!camera.raytracingShader.empty()){
            out << "    camera.raytracingShader = "
                << cppString(camera.raytracingShader) << ";\n";
        }
    }

    if(object.props.light.has_value()){
        const LightPropData& light = *object.props.light;
        out << "\n";
        out << "    light.type = LightType::"
            << (light.type == "point" ? "Point" : "Directional") << ";\n";
        out << "    light.color = {"
            << num(light.color[0]) << ", "
            << num(light.color[1]) << ", "
            << num(light.color[2]) << "};\n";
        out << "    light.intensity = " << num(light.intensity) << ";\n";
        out << "    light.range = " << num(light.range) << ";\n";
    }

    if(object.props.animator.has_value()){
        const AnimatorPropData& animator = *object.props.animator;
        out << "\n";
        // AnimatorProp is mixed in as a property base, so its control fields
        // are direct members of the generated object.
        // Qualify through the base: audio props also have clip/loop/autoplay.
        out << "    AnimatorProp::clip = " << cppString(animator.clip) << ";\n";
        out << "    AnimatorProp::speed = " << floatLiteral(animator.speed) << ";\n";
        out << "    AnimatorProp::loop = " << (animator.loop ? "true" : "false") << ";\n";
        out << "    AnimatorProp::autoplay = " << (animator.autoplay ? "true" : "false") << ";\n";
    }

    if(object.props.audioEmitter.has_value()){
        const AudioEmitterPropData& emitter = *object.props.audioEmitter;
        out << "\n";
        out << "    AudioEmitterProp::clip = " << cppString(emitter.clip) << ";\n";
        out << "    AudioEmitterProp::autoplay = "
            << (emitter.autoplay ? "true" : "false") << ";\n";
        out << "    AudioEmitterProp::loop = "
            << (emitter.loop ? "true" : "false") << ";\n";
        out << "    AudioEmitterProp::volume = " << floatLiteral(emitter.volume) << ";\n";
        out << "    AudioEmitterProp::pitch = " << floatLiteral(emitter.pitch) << ";\n";
        out << "    AudioEmitterProp::attenuationModel = "
            << attenuationModelEnumerator(emitter.attenuationModel) << ";\n";
        out << "    AudioEmitterProp::minDistance = "
            << floatLiteral(emitter.minDistance) << ";\n";
        out << "    AudioEmitterProp::maxDistance = "
            << floatLiteral(emitter.maxDistance) << ";\n";
        out << "    AudioEmitterProp::rolloff = "
            << floatLiteral(emitter.rolloff) << ";\n";
        out << "    AudioEmitterProp::innerAngle = "
            << floatLiteral(emitter.innerAngle) << ";\n";
        out << "    AudioEmitterProp::outerAngle = "
            << floatLiteral(emitter.outerAngle) << ";\n";
        out << "    AudioEmitterProp::outerGain = "
            << floatLiteral(emitter.outerGain) << ";\n";
        out << "    AudioEmitterProp::doppler = "
            << floatLiteral(emitter.doppler) << ";\n";
        out << "    AudioEmitterProp::occlusion = "
            << (emitter.occlusion ? "true" : "false") << ";\n";
        out << "    AudioEmitterProp::reflections = "
            << (emitter.reflections ? "true" : "false") << ";\n";
    }

    if(object.props.audioSource2D.has_value()){
        const AudioSource2DPropData& source = *object.props.audioSource2D;
        out << "\n";
        out << "    AudioSource2DProp::clip = " << cppString(source.clip) << ";\n";
        out << "    AudioSource2DProp::autoplay = "
            << (source.autoplay ? "true" : "false") << ";\n";
        out << "    AudioSource2DProp::loop = "
            << (source.loop ? "true" : "false") << ";\n";
        out << "    AudioSource2DProp::volume = " << floatLiteral(source.volume) << ";\n";
        out << "    AudioSource2DProp::pitch = " << floatLiteral(source.pitch) << ";\n";
        out << "    AudioSource2DProp::pan = " << floatLiteral(source.pan) << ";\n";
    }

    if(object.props.acoustic.has_value()){
        const AcousticPropData& acoustic = *object.props.acoustic;
        out << "\n";
        out << "    AcousticProp::enabled = "
            << (acoustic.enabled ? "true" : "false") << ";\n";
        out << "    AcousticProp::geometry = AcousticProp::Geometry::"
            << (acoustic.geometry == "mesh" ? "Mesh"
                : (acoustic.geometry == "box" ? "Box" : "Auto")) << ";\n";
        out << "    AcousticProp::absorption = {"
            << floatLiteral(static_cast<float>(acoustic.absorption[0])) << ", "
            << floatLiteral(static_cast<float>(acoustic.absorption[1])) << ", "
            << floatLiteral(static_cast<float>(acoustic.absorption[2])) << "};\n";
        out << "    AcousticProp::transmission = {"
            << floatLiteral(static_cast<float>(acoustic.transmission[0])) << ", "
            << floatLiteral(static_cast<float>(acoustic.transmission[1])) << ", "
            << floatLiteral(static_cast<float>(acoustic.transmission[2])) << "};\n";
        out << "    AcousticProp::scattering = "
            << floatLiteral(static_cast<float>(acoustic.scattering)) << ";\n";
    }

    if(object.props.rect.has_value()){
        const Rect2DPropData& rect = *object.props.rect;
        out << "\n";
        out << "    color = {"
            << num(rect.color[0]) << ", "
            << num(rect.color[1]) << ", "
            << num(rect.color[2]) << ", "
            << num(rect.color[3]) << "};\n";
    }

    if(object.props.text.has_value()){
        const TextPropData& text = *object.props.text;
        out << "\n";
        out << "    TextProp::text = " << cppString(text.text) << ";\n";
        out << "    TextProp::font = " << cppString(text.font) << ";\n";
        out << "    TextProp::fontSize = " << num(text.fontSize) << ";\n";
        out << "    TextProp::color = Vec4{"
            << num(text.color[0]) << ", "
            << num(text.color[1]) << ", "
            << num(text.color[2]) << ", "
            << num(text.color[3]) << "};\n";
        out << "    TextProp::hAlign = TextProp::HAlign::"
            << (text.hAlign == "center" ? "Center"
                : (text.hAlign == "right" ? "Right" : "Left")) << ";\n";
        out << "    TextProp::vAlign = TextProp::VAlign::"
            << (text.vAlign == "middle" ? "Middle"
                : (text.vAlign == "bottom" ? "Bottom" : "Top")) << ";\n";
        out << "    TextProp::lineSpacing = " << num(text.lineSpacing) << ";\n";
        out << "    TextProp::maxWidth = " << num(text.maxWidth) << ";\n";
    }

    if(object.props.text3D.has_value()){
        const Text3DPropData& text = *object.props.text3D;
        out << "\n";
        out << "    Text3DProp::text = " << cppString(text.text) << ";\n";
        out << "    Text3DProp::font = " << cppString(text.font) << ";\n";
        out << "    Text3DProp::fontSize = " << num(text.fontSize) << ";\n";
        out << "    Text3DProp::color = Vec4{"
            << num(text.color[0]) << ", "
            << num(text.color[1]) << ", "
            << num(text.color[2]) << ", "
            << num(text.color[3]) << "};\n";
        out << "    Text3DProp::hAlign = Text3DProp::HAlign::"
            << (text.hAlign == "center" ? "Center"
                : (text.hAlign == "right" ? "Right" : "Left")) << ";\n";
        out << "    Text3DProp::vAlign = Text3DProp::VAlign::"
            << (text.vAlign == "middle" ? "Middle"
                : (text.vAlign == "bottom" ? "Bottom" : "Top")) << ";\n";
        out << "    Text3DProp::lineSpacing = " << num(text.lineSpacing) << ";\n";
        out << "    Text3DProp::maxWidth = " << num(text.maxWidth) << ";\n";
        out << "    Text3DProp::billboard = "
            << (text.billboard ? "true" : "false") << ";\n";
    }

    if(object.props.sprite.has_value()){
        const SpritePropData& sprite = *object.props.sprite;
        out << "\n";
        out << "    SpriteProp::source = " << cppString(sprite.source) << ";\n";
        out << "    SpriteProp::color = Vec4{"
            << num(sprite.color[0]) << ", "
            << num(sprite.color[1]) << ", "
            << num(sprite.color[2]) << ", "
            << num(sprite.color[3]) << "};\n";
        out << "    SpriteProp::uv = Vec4{"
            << num(sprite.uv[0]) << ", "
            << num(sprite.uv[1]) << ", "
            << num(sprite.uv[2]) << ", "
            << num(sprite.uv[3]) << "};\n";
        out << "    SpriteProp::filter = SpriteProp::Filter::"
            << (sprite.filter == "nearest" ? "Nearest" : "Linear") << ";\n";
        out << "    SpriteProp::flipX = "
            << (sprite.flipX ? "true" : "false") << ";\n";
        out << "    SpriteProp::flipY = "
            << (sprite.flipY ? "true" : "false") << ";\n";
    }

    if(object.props.svg.has_value()){
        const SvgPropData& svg = *object.props.svg;
        out << "\n";
        out << "    SvgProp::source = " << cppString(svg.source) << ";\n";
        out << "    SvgProp::color = Vec4{"
            << num(svg.color[0]) << ", "
            << num(svg.color[1]) << ", "
            << num(svg.color[2]) << ", "
            << num(svg.color[3]) << "};\n";
    }

    if(object.props.video.has_value()){
        const VideoPropData& video = *object.props.video;
        out << "\n";
        out << "    VideoProp::source = " << cppString(video.source) << ";\n";
        out << "    VideoProp::loop = " << (video.loop ? "true" : "false") << ";\n";
        out << "    VideoProp::autoplay = "
            << (video.autoplay ? "true" : "false") << ";\n";
        out << "    VideoProp::speed = " << num(video.speed) << ";\n";
        out << "    VideoProp::opacity = " << num(video.opacity) << ";\n";
        out << "    VideoProp::fit = VideoProp::Fit::"
            << (video.fit == "stretch" ? "Stretch"
                : (video.fit == "cover" ? "Cover" : "Contain")) << ";\n";
    }

    if(object.props.particleSystem.has_value()){
        const ParticleSystemPropData& particles = *object.props.particleSystem;
        out << "\n";
        out << "    ParticleSystemProp::texture = "
            << cppString(particles.texture) << ";\n";
        out << "    ParticleSystemProp::maxParticles = "
            << particles.maxParticles << ";\n";
        out << "    ParticleSystemProp::duration = " << num(particles.duration) << ";\n";
        out << "    ParticleSystemProp::loop = "
            << (particles.loop ? "true" : "false") << ";\n";
        out << "    ParticleSystemProp::autoplay = "
            << (particles.autoplay ? "true" : "false") << ";\n";
        out << "    ParticleSystemProp::emissionRate = "
            << num(particles.emissionRate) << ";\n";
        out << "    ParticleSystemProp::burstCount = "
            << particles.burstCount << ";\n";
        out << "    ParticleSystemProp::lifetime = Vec2{"
            << num(particles.lifetime[0]) << ", "
            << num(particles.lifetime[1]) << "};\n";
        out << "    ParticleSystemProp::startSpeed = Vec2{"
            << num(particles.startSpeed[0]) << ", "
            << num(particles.startSpeed[1]) << "};\n";
        out << "    ParticleSystemProp::startSize = Vec2{"
            << num(particles.startSize[0]) << ", "
            << num(particles.startSize[1]) << "};\n";
        out << "    ParticleSystemProp::startColor = Vec4{"
            << num(particles.startColor[0]) << ", "
            << num(particles.startColor[1]) << ", "
            << num(particles.startColor[2]) << ", "
            << num(particles.startColor[3]) << "};\n";
        out << "    ParticleSystemProp::endColor = Vec4{"
            << num(particles.endColor[0]) << ", "
            << num(particles.endColor[1]) << ", "
            << num(particles.endColor[2]) << ", "
            << num(particles.endColor[3]) << "};\n";
        out << "    ParticleSystemProp::gravity = Vec3{"
            << num(particles.gravity[0]) << ", "
            << num(particles.gravity[1]) << ", "
            << num(particles.gravity[2]) << "};\n";
        out << "    ParticleSystemProp::shape = ParticleSystemProp::Shape::"
            << (particles.shape == "sphere" ? "Sphere"
                : (particles.shape == "box" ? "Box" : "Point")) << ";\n";
        out << "    ParticleSystemProp::shapeSize = Vec3{"
            << num(particles.shapeSize[0]) << ", "
            << num(particles.shapeSize[1]) << ", "
            << num(particles.shapeSize[2]) << "};\n";
        out << "    ParticleSystemProp::simulateInWorldSpace = "
            << (particles.simulateInWorldSpace ? "true" : "false") << ";\n";
        out << "    ParticleSystemProp::blendMode = ParticleSystemProp::BlendMode::"
            << (particles.blendMode == "additive" ? "Additive" : "Alpha") << ";\n";
        out << "    ParticleSystemProp::seed = " << particles.seed << ";\n";
    }

    if(object.props.particleSystem2D.has_value()){
        const ParticleSystem2DPropData& particles =
            *object.props.particleSystem2D;
        out << "\n";
        out << "    ParticleSystem2DProp::texture = "
            << cppString(particles.texture) << ";\n";
        out << "    ParticleSystem2DProp::maxParticles = "
            << particles.maxParticles << ";\n";
        out << "    ParticleSystem2DProp::duration = " << num(particles.duration) << ";\n";
        out << "    ParticleSystem2DProp::loop = "
            << (particles.loop ? "true" : "false") << ";\n";
        out << "    ParticleSystem2DProp::autoplay = "
            << (particles.autoplay ? "true" : "false") << ";\n";
        out << "    ParticleSystem2DProp::emissionRate = "
            << num(particles.emissionRate) << ";\n";
        out << "    ParticleSystem2DProp::burstCount = "
            << particles.burstCount << ";\n";
        out << "    ParticleSystem2DProp::lifetime = Vec2{"
            << num(particles.lifetime[0]) << ", "
            << num(particles.lifetime[1]) << "};\n";
        out << "    ParticleSystem2DProp::startSpeed = Vec2{"
            << num(particles.startSpeed[0]) << ", "
            << num(particles.startSpeed[1]) << "};\n";
        out << "    ParticleSystem2DProp::startSize = Vec2{"
            << num(particles.startSize[0]) << ", "
            << num(particles.startSize[1]) << "};\n";
        out << "    ParticleSystem2DProp::startColor = Vec4{"
            << num(particles.startColor[0]) << ", "
            << num(particles.startColor[1]) << ", "
            << num(particles.startColor[2]) << ", "
            << num(particles.startColor[3]) << "};\n";
        out << "    ParticleSystem2DProp::endColor = Vec4{"
            << num(particles.endColor[0]) << ", "
            << num(particles.endColor[1]) << ", "
            << num(particles.endColor[2]) << ", "
            << num(particles.endColor[3]) << "};\n";
        out << "    ParticleSystem2DProp::gravity = Vec2{"
            << num(particles.gravity[0]) << ", "
            << num(particles.gravity[1]) << "};\n";
        out << "    ParticleSystem2DProp::shape = ParticleSystem2DProp::Shape::"
            << (particles.shape == "circle" ? "Circle"
                : (particles.shape == "rect" ? "Rect" : "Point")) << ";\n";
        out << "    ParticleSystem2DProp::shapeSize = Vec2{"
            << num(particles.shapeSize[0]) << ", "
            << num(particles.shapeSize[1]) << "};\n";
        out << "    ParticleSystem2DProp::simulateInWorldSpace = "
            << (particles.simulateInWorldSpace ? "true" : "false") << ";\n";
        out << "    ParticleSystem2DProp::blendMode = ParticleSystem2DProp::BlendMode::"
            << (particles.blendMode == "additive" ? "Additive" : "Alpha") << ";\n";
        out << "    ParticleSystem2DProp::seed = " << particles.seed << ";\n";
    }

    int behaviorIndex = 0;
    for(const std::string& raw : object.behaviors){
        const BehaviorInfo info = behaviorInfo(raw);
        out << "\n";
        out << "    " << info.className << "* behavior" << behaviorIndex
            << " = static_cast<" << info.className << "*>(this);\n";
        out << "    behavior" << behaviorIndex << "->setOwner(this);\n";
        out << "    registerBehavior(behavior" << behaviorIndex << ");\n";
        ++behaviorIndex;
    }

    out << "}\n";

    if(!object.behaviors.empty()){
        out << "\n" << object.className << "::~" << object.className << "(){\n";
        out << "    destroyBehaviors();\n";
        out << "}\n";
    }

    return out.str();
}

std::string generateEngineStateHeader(
    const Project& project,
    const std::vector<const ObjectData*>& ordered,
    const std::vector<const ObjectData*>& ordered3D,
    const std::vector<const ObjectData*>& ordered2D,
    const std::unordered_map<int, std::string>& memberNames,
    const std::unordered_map<int, std::string>& pipeMemberNames
){
    (void)project;
    std::ostringstream out;
    out << fileHeader(nullptr);
    out << "#pragma once\n\n";
    out << "#include <engine/objects/BasicObject.hpp>\n";
    out << "#include <engine/objects/BasicObject2D.hpp>\n";
    out << "#include <engine/objects/GraphicPipe.hpp>\n";
    out << "#include <engine/PipelineMappingGraph.hpp>\n";
    out << "#include <engine/audio/AudioGraph.hpp>\n\n";
    for(const ObjectData* object : ordered){
        out << "#include " << cppString("Classes/" + object->className + ".hpp") << "\n";
    }
    out << "\n";
    out << "class EngineState {\n";
    out << "public:\n";
    out << "    EngineState();\n\n";
    out << "    BasicObject* root3D(){ return &"
        << memberNames.at(ordered3D.front()->id) << "; }\n";
    out << "    BasicObject2D* root2D(){ return &"
        << memberNames.at(ordered2D.front()->id) << "; }\n\n";
    out << "    PipelineMappingGraph pipelineMappingGraph();\n\n";
    out << "    AudioGraph audioGraph();\n\n";
    out << "    AudioPipeline audioPipeline();\n\n";
    out << "private:\n";
    for(const ObjectData* object : ordered){
        out << "    " << object->className << " "
            << memberNames.at(object->id) << ";\n";
    }
    for(const PipeData& pipe : project.engine.pipes){
        out << "    GraphicPipe " << pipeMemberNames.at(pipe.id) << ";\n";
    }
    out << "};\n";
    return out.str();
}

std::string generateEngineStateSource(
    const Project& project,
    const std::vector<const ObjectData*>& ordered,
    const std::unordered_map<int, std::string>& memberNames,
    const std::unordered_map<int, std::string>& pipeMemberNames
){
    std::ostringstream out;
    out << fileHeader(nullptr);
    out << "#include \"EngineState.hpp\"\n\n";
    out << "#include <unordered_map>\n\n";
    out << "EngineState::EngineState(){\n";

    for(const ObjectData* object : ordered){
        const std::string& member = memberNames.at(object->id);
        for(const int childId : object->children){
            const auto childIt = memberNames.find(childId);
            if(childIt != memberNames.end()){
                out << "    " << member << ".const_children.push_back(&"
                    << childIt->second << ");\n";
            }
        }
    }

    bool wroteBinding = false;
    for(const ObjectData* object : ordered){
        const std::string& member = memberNames.at(object->id);
        if(object->props.graphicPipeInput.has_value()){
            const int pipeId = object->props.graphicPipeInput->pipe;
            if(pipeId > 0 && pipeMemberNames.count(pipeId) != 0){
                if(!wroteBinding){
                    out << "\n";
                    wroteBinding = true;
                }
                out << "    " << member << ".pipe = &" << pipeMemberNames.at(pipeId) << ";\n";
            }
        }
        if(object->props.canvas.has_value()){
            const int pipeId = object->props.canvas->pipe;
            if(pipeId > 0 && pipeMemberNames.count(pipeId) != 0){
                if(!wroteBinding){
                    out << "\n";
                    wroteBinding = true;
                }
                out << "    " << member << ".canvas.pipe = &"
                    << pipeMemberNames.at(pipeId) << ";\n";
            }
        }
    }

    out << "}\n\n";

    const PipelineGraph pipelineGraph = buildPipelineGraph(project);
    std::unordered_map<int, int> nodeIndices;
    for(std::size_t index = 0; index < pipelineGraph.nodes.size(); ++index){
        nodeIndices[pipelineGraph.nodes[index].objectId] =
            static_cast<int>(index);
    }

    out << "PipelineMappingGraph EngineState::pipelineMappingGraph(){\n";
    out << "    PipelineMappingGraph graph;\n";
    for(const PipelineNode& node : pipelineGraph.nodes){
        if(node.category == PipelineNodeCategory::Object){
            const auto memberIt = memberNames.find(node.objectId);
            if(memberIt == memberNames.end()){
                continue;
            }
            if(node.world == World::ThreeD){
                out << "    graph.nodes.push_back(PipelineMappingNode{&"
                    << memberIt->second << ", nullptr, "
                    << "PipelineMappingNodeKind::Camera});\n";
            }else{
                out << "    graph.nodes.push_back(PipelineMappingNode{nullptr, &"
                    << memberIt->second << ", "
                    << "PipelineMappingNodeKind::Canvas});\n";
            }
            continue;
        }

        out << "    graph.nodes.push_back(PipelineMappingNode{nullptr, nullptr, "
            << mappingNodeKindName(node.toolKind) << ", "
            << floatLiteral(node.toolFactor) << ", {"
            << floatLiteral(static_cast<float>(node.toolColor[0])) << ", "
            << floatLiteral(static_cast<float>(node.toolColor[1])) << ", "
            << floatLiteral(static_cast<float>(node.toolColor[2])) << ", "
            << floatLiteral(static_cast<float>(node.toolColor[3])) << "}, "
            << node.toolValue << ", "
            << cppString(node.toolImage) << "});\n";
    }

    const auto emitLinks = [&](const std::vector<PipelineLink>& links){
        for(const PipelineLink& link : links){
            const auto sourceIt = nodeIndices.find(link.fromObjectId);
            const auto targetIt = nodeIndices.find(link.toObjectId);
            if(sourceIt == nodeIndices.end() ||
               targetIt == nodeIndices.end()){
                continue;
            }
            out << "    graph.links.push_back(PipelineMappingLink{"
                << sourceIt->second << ", " << targetIt->second
                << ", "
                << (link.kind == PipelinePortKind::Image
                    ? "PipelineMappingPortKind::Image"
                    : "PipelineMappingPortKind::Integer")
                << ", " << (link.dynamic ? "true" : "false")
                << ", " << (link.dynamic ? "true" : "false")
                << ", " << cppString(link.fromPort)
                << ", " << cppString(link.toPort) << "});\n";
        }
    };
    emitLinks(pipelineGraph.dynamicLinks);
    emitLinks(pipelineGraph.propertyLinks);

    out << "    graph.order = {";
    bool firstOrder = true;
    for(const int nodeId : pipelineGraph.topoOrder){
        const auto indexIt = nodeIndices.find(nodeId);
        if(indexIt == nodeIndices.end()){
            continue;
        }
        if(!firstOrder){
            out << ", ";
        }
        firstOrder = false;
        out << indexIt->second;
    }
    out << "};\n";
    out << "    return graph;\n";
    out << "}\n";

    const AudioPipeline& audioPipeline = project.engine.audioPipeline;
    out << "\nAudioPipeline EngineState::audioPipeline(){\n";
    out << "    AudioPipeline pipeline;\n";
    out << "    pipeline.sampleRate = "
        << static_cast<long long>(audioPipeline.sampleRate) << ";\n";
    out << "    pipeline.maxVoices = "
        << static_cast<long long>(audioPipeline.maxVoices) << ";\n";
    out << "    pipeline.acoustics.quality = "
        << cppString(audioPipeline.acoustics.quality) << ";\n";
    out << "    pipeline.acoustics.maxDistance = "
        << num(audioPipeline.acoustics.maxDistance) << ";\n";
    out << "    pipeline.acoustics.hrtf = "
        << (audioPipeline.acoustics.hrtf ? "true" : "false") << ";\n";
    out << "    pipeline.doppler.enabled = "
        << (audioPipeline.doppler.enabled ? "true" : "false") << ";\n";
    out << "    pipeline.doppler.speedOfSound = "
        << num(audioPipeline.doppler.speedOfSound) << ";\n";
    out << "    pipeline.doppler.metersPerUnit = "
        << num(audioPipeline.doppler.metersPerUnit) << ";\n";
    out << "    pipeline.doppler.maxShift = "
        << num(audioPipeline.doppler.maxShift) << ";\n";
    out << "    return pipeline;\n";
    out << "}\n";

    // Audio graph mirrors the image pipeline mapping graph: object component
    // nodes own component pointers, tool nodes carry AudioEffectConfig values,
    // and the two fixed channel outputs are always present.
    out << "\nAudioGraph EngineState::audioGraph(){\n";
    out << "    AudioGraph graph;\n";
    out << "    std::unordered_map<int, int> nodeIndexById;\n";
    out << "    const auto addSourceNode = [&](int nodeId, AudioGraphNodeKind kind, const void* owner){\n";
    out << "        AudioGraphNode node;\n";
    out << "        node.kind = kind;\n";
    out << "        node.owner = owner;\n";
    out << "        nodeIndexById[nodeId] = static_cast<int>(graph.nodes.size());\n";
    out << "        graph.nodes.push_back(node);\n";
    out << "    };\n";
    for(const auto& entry : project.objects){
        const ObjectData& object = entry.second;
        const auto memberIt = memberNames.find(object.id);
        if(memberIt == memberNames.end()){
            continue;
        }
        if(object.props.audioSource2D.has_value()){
            out << "    addSourceNode("
                << audioComponentNodeId(
                    object.id, AudioComponentKind::Source2D
                )
                << ", AudioGraphNodeKind::Source2D, "
                << "static_cast<const void*>(static_cast<const AudioSource2DProp*>(&"
                << memberIt->second << ")));\n";
        }
        if(object.props.recorder.has_value()){
            out << "    addSourceNode("
                << audioComponentNodeId(
                    object.id, AudioComponentKind::Recorder
                )
                << ", AudioGraphNodeKind::Recorder, "
                << "static_cast<const void*>(static_cast<const RecorderProp*>(&"
                << memberIt->second << ")));\n";
        }
    }
    for(const AudioToolData& tool : project.engine.audioTools){
        out << "    {\n";
        out << "        AudioGraphNode node;\n";
        if(tool.effect.type == "empty"){
            out << "        node.kind = AudioGraphNodeKind::Silence;\n";
        }else if(tool.effect.type == "equalizer" && tool.eqCurve.size() == 1){
            // A single-point EQ curve controls the whole line up/down; realize
            // it as a broadband graph gain instead of four fixed EFX bands.
            out << "        node.kind = AudioGraphNodeKind::Effect;\n";
            out << "        node.effect.type = \"gain\";\n";
            const double gain = std::clamp(
                std::pow(10.0, tool.eqCurve.front().gainDb / 20.0),
                0.126,
                7.943
            );
            out << "        node.effect.params[\"gain\"] = "
                << num(gain) << ";\n";
        }else{
            out << "        node.kind = AudioGraphNodeKind::Effect;\n";
            out << "        node.effect.type = " << cppString(tool.effect.type) << ";\n";
            for(const auto& parameter : tool.effect.params){
                out << "        node.effect.params[" << cppString(parameter.first)
                    << "] = " << num(parameter.second) << ";\n";
            }
            if(tool.effect.type == "equalizer"){
                for(const AudioEqPointData& point : tool.eqCurve){
                    out << "        node.effect.curve.push_back(AudioEqPoint{"
                        << num(point.frequency) << ", "
                        << num(point.gainDb) << "});\n";
                }
            }
        }
        out << "        nodeIndexById[" << tool.id
            << "] = static_cast<int>(graph.nodes.size());\n";
        out << "        graph.nodes.push_back(node);\n";
        out << "    }\n";
    }
    out << "    {\n";
    out << "        AudioGraphNode node;\n";
    out << "        node.kind = AudioGraphNodeKind::Silence;\n";
    out << "        nodeIndexById[kAudioEmptySourceNodeId] = static_cast<int>(graph.nodes.size());\n";
    out << "        graph.nodes.push_back(node);\n";
    out << "    }\n";
    out << "    {\n";
    out << "        AudioGraphNode node;\n";
    out << "        node.kind = AudioGraphNodeKind::Output;\n";
    out << "        node.outputChannel = 1;\n";
    out << "        nodeIndexById[kAudioLeftOutputNodeId] = static_cast<int>(graph.nodes.size());\n";
    out << "        graph.nodes.push_back(node);\n";
    out << "    }\n";
    out << "    {\n";
    out << "        AudioGraphNode node;\n";
    out << "        node.kind = AudioGraphNodeKind::Output;\n";
    out << "        node.outputChannel = 2;\n";
    out << "        nodeIndexById[kAudioRightOutputNodeId] = static_cast<int>(graph.nodes.size());\n";
    out << "        graph.nodes.push_back(node);\n";
    out << "    }\n";
    for(const AudioLinkData& link : project.engine.audioLinks){
        out << "    {\n";
        out << "        const auto from = nodeIndexById.find(" << link.sourceNode << ");\n";
        out << "        const auto to = nodeIndexById.find(" << link.targetNode << ");\n";
        out << "        if(from != nodeIndexById.end() && to != nodeIndexById.end()){\n";
        out << "            graph.links.push_back(AudioGraphLink{from->second, to->second, "
            << cppString(link.sourcePort) << ", " << cppString(link.targetPort)
            << "});\n";
        out << "        }\n";
        out << "    }\n";
    }
    out << "    return graph;\n";
    out << "}\n";
    return out.str();
}

std::string generateEnginePropertiesHeader(const Project& project){
    EngineWindowData window;
    WindowData mirror;
    resolveProjectWindow(project.data, window, mirror);
    const std::string title = window.title.empty() ? project.data.name : window.title;

    std::ostringstream out;
    out << fileHeader(nullptr);
    out << "#pragma once\n\n";
    out << "#include <engine/EngineProperties.hpp>\n\n";
    out << "inline EngineProperties projectEngineProperties(){\n";
    out << "    EngineProperties properties;\n";
    if(window.x.has_value()){
        out << "    properties.graphics.window.x = " << *window.x << ";\n";
    }
    if(window.y.has_value()){
        out << "    properties.graphics.window.y = " << *window.y << ";\n";
    }
    out << "    properties.graphics.window.width = " << window.width << ";\n";
    out << "    properties.graphics.window.height = " << window.height << ";\n";
    out << "    properties.graphics.window.title = " << cppString(title) << ";\n";
    out << "    properties.graphics.window.resizable = "
        << (window.resizable ? "true" : "false") << ";\n";
    out << "    properties.audio.masterVolume = "
        << floatLiteral(static_cast<float>(project.data.engine.audio.masterVolume)) << ";\n";
    out << "    properties.audio.muted = "
        << (project.data.engine.audio.muted ? "true" : "false") << ";\n";
    out << "    properties.logic.frameRate = "
        << doubleLiteral(project.data.engine.logic.frameRate) << ";\n";
    out << "    return properties;\n";
    out << "}\n";
    return out.str();
}

std::string generateMainSource(const Project& project){
    std::ostringstream out;
    out << fileHeader(nullptr);
    out << "#include \"EngineState.hpp\"\n\n";
    out << "#include \"EngineProperties.hpp\"\n\n";
    out << "#include <engine/Engine.hpp>\n\n";
    out << "#include <algorithm>\n";
    out << "#include <atomic>\n";
    out << "#include <chrono>\n";
    out << "#include <cstdio>\n";
    out << "#include <exception>\n";
    out << "#include <filesystem>\n";
    out << "#include <stdexcept>\n";
    out << "#include <system_error>\n";
    out << "#include <thread>\n\n";
    out << "namespace {\n\n";
    out << "std::filesystem::path executableDirectory(int argc, char** argv){\n";
    out << "    if(argc > 0 && argv[0] != nullptr){\n";
    out << "        std::error_code error;\n";
    out << "        const std::filesystem::path executable =\n";
    out << "            std::filesystem::absolute(argv[0], error);\n";
    out << "        if(!error){\n";
    out << "            return executable.lexically_normal().parent_path();\n";
    out << "        }\n";
    out << "    }\n";
    out << "    return std::filesystem::current_path();\n";
    out << "}\n\n";
    out << "std::atomic<bool> stopRequested{false};\n";
    out << "std::atomic<bool> renderFailed{false};\n";
    out << "std::exception_ptr renderError;\n\n";
    out << "void logicFrameLoop(Engine& engine, double logicFrameRate){\n";
    out << "    const double fixedDelta =\n";
    out << "        1.0 / (logicFrameRate > 0.0 ? logicFrameRate : 60.0);\n";
    out << "    constexpr int maxCatchUpSteps = 8;\n\n";
    out << "    auto previous = std::chrono::steady_clock::now();\n";
    out << "    double accumulator = 0.0;\n\n";
    out << "    while(!engine.shouldClose()){\n";
    out << "        if(renderFailed.load(std::memory_order_acquire)){\n";
    out << "            break;\n";
    out << "        }\n\n";
    out << "        engine.pollEvents();\n\n";
    out << "        const auto now = std::chrono::steady_clock::now();\n";
    out << "        const double frameSeconds = std::min(\n";
    out << "            std::chrono::duration<double>(now - previous).count(), 0.25);\n";
    out << "        previous = now;\n";
    out << "        accumulator += frameSeconds;\n\n";
    out << "        int steps = 0;\n";
    out << "        while(accumulator >= fixedDelta && steps < maxCatchUpSteps){\n";
    out << "            engine.advance(fixedDelta);\n";
    out << "            accumulator -= fixedDelta;\n";
    out << "            ++steps;\n";
    out << "        }\n";
    out << "        if(steps == maxCatchUpSteps){\n";
    out << "            accumulator = 0.0;\n";
    out << "        }\n\n";
    out << "        const auto sleepUntil = now + std::chrono::duration_cast<\n";
    out << "            std::chrono::steady_clock::duration>(\n";
    out << "            std::chrono::duration<double>(\n";
    out << "                std::max(0.0, fixedDelta - accumulator)));\n";
    out << "        while(!engine.shouldClose() &&\n";
    out << "              !renderFailed.load(std::memory_order_acquire)){\n";
    out << "            engine.pollEvents();\n";
    out << "            const auto remaining = std::chrono::duration<double>(\n";
    out << "                sleepUntil - std::chrono::steady_clock::now()).count();\n";
    out << "            if(remaining <= 0.0){\n";
    out << "                break;\n";
    out << "            }\n";
    out << "            std::this_thread::sleep_for(\n";
    out << "                std::chrono::duration<double>(\n";
    out << "                    std::min(remaining, 0.004)));\n";
    out << "        }\n";
    out << "    }\n";
    out << "}\n\n";
    out << "void renderFrameLoop(Engine& engine){\n";
    out << "    try{\n";
    out << "        while(!engine.shouldClose() &&\n";
    out << "              !stopRequested.load(std::memory_order_acquire)){\n";
    out << "            engine.render();\n";
    out << "        }\n";
    out << "    }catch(...){\n";
    out << "        renderError = std::current_exception();\n";
    out << "        renderFailed.store(true, std::memory_order_release);\n";
    out << "    }\n";
    out << "}\n\n";
    out << "} // namespace\n\n";
    out << "int main(int argc, char** argv){\n";
    out << "    try{\n";
    out << "        // Project builds keep the executable in Bin/ next to the\n";
    out << "        // project root; a packaged game puts the executable and\n";
    out << "        // Assets/ together. Pick whichever directory owns Assets/.\n";
    out << "        std::filesystem::path projectRoot =\n";
    out << "            executableDirectory(argc, argv);\n";
    out << "        if(!std::filesystem::is_directory(projectRoot / \"Assets\") &&\n";
    out << "           std::filesystem::is_directory(\n";
    out << "               projectRoot.parent_path() / \"Assets\")){\n";
    out << "            projectRoot = projectRoot.parent_path();\n";
    out << "        }\n";
    out << "        std::filesystem::current_path(projectRoot);\n\n";
    out << "        engineg::setAssetRoot(projectRoot / \"Assets\");\n\n";
    out << "        EngineState state;\n";
    out << "        Engine engine(\n";
    out << "            state.root3D(),\n";
    out << "            state.root2D(),\n";
    out << "            projectEngineProperties()\n";
    out << "        );\n\n";
    out << "        engine.setPipelineMappingGraph(state.pipelineMappingGraph());\n\n";
    out << "        engine.setAudioGraph(state.audioGraph());\n\n";
    out << "        engine.setAudioPipeline(state.audioPipeline());\n\n";
    out << "        std::thread renderThread(renderFrameLoop, std::ref(engine));\n\n";
    out << "        std::exception_ptr logicError;\n";
    out << "        try{\n";
    out << "            logicFrameLoop(engine, projectEngineProperties().logic.frameRate);\n";
    out << "        }catch(...){\n";
    out << "            logicError = std::current_exception();\n";
    out << "        }\n\n";
    out << "        stopRequested.store(true, std::memory_order_release);\n";
    out << "        renderThread.join();\n\n";
    out << "        if(logicError != nullptr){\n";
    out << "            std::rethrow_exception(logicError);\n";
    out << "        }\n";
    out << "        if(renderError != nullptr){\n";
    out << "            std::rethrow_exception(renderError);\n";
    out << "        }\n";
    out << "    }catch(const std::exception& exception){\n";
    out << "        std::fprintf(stderr, \""
        << project.data.target << ": %s\\n\", exception.what());\n";
    out << "        return 1;\n";
    out << "    }\n\n";
    out << "    return 0;\n";
    out << "}\n";
    return out.str();
}

bool writeText(const fs::path& path, const std::string& text, std::string& error){
    std::error_code filesystemError;
    fs::create_directories(path.parent_path(), filesystemError);
    if(filesystemError){
        error = Strings::format(
            "engineg.codegen.error.create_directory",
            path.parent_path().generic_string(),
            filesystemError.message()
        );
        return false;
    }

    // Make code generation CMake-friendly: keep unchanged files untouched so
    // their timestamps stay stable and incremental builds skip them.
    if(fs::is_regular_file(path, filesystemError)){
        std::ifstream existing(path, std::ios::binary);
        if(existing){
            std::ostringstream current;
            current << existing.rdbuf();
            if(current.str() == text){
                return true;
            }
        }
    }

    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if(!stream){
        error = Strings::format(
            "engineg.codegen.error.cannot_open_for_writing",
            path.generic_string()
        );
        return false;
    }
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    if(!stream.good()){
        error = Strings::format(
            "engineg.codegen.error.cannot_write",
            path.generic_string()
        );
        return false;
    }
    return true;
}

struct GenerationContext {
    std::vector<const ObjectData*> ordered;
    std::vector<const ObjectData*> ordered3D;
    std::vector<const ObjectData*> ordered2D;
    std::unordered_map<int, std::string> memberNames;
    std::unordered_map<int, std::string> pipeMemberNames;
};

bool collectGenerationContext(
    const Project& project,
    const fs::path& projectRoot,
    GenerationContext& context,
    std::string& error
){
    error.clear();

    const ValidationResult validation = validateProject(project, projectRoot);
    if(validation.hasErrors()){
        error = Strings::format(
            "engineg.codegen.error.validation_errors",
            validation.summary()
        );
        return false;
    }

    context.ordered3D = depthFirstOrder(
        project,
        project.engine.world3D,
        {}
    );
    context.ordered2D = depthFirstOrder(
        project,
        project.engine.ui2D,
        {}
    );
    if(context.ordered3D.empty() || context.ordered2D.empty()){
        error = Strings::getString(
            "engineg.codegen.error.roots_missing"
        );
        return false;
    }

    context.ordered.insert(
        context.ordered.end(),
        context.ordered3D.begin(),
        context.ordered3D.end()
    );
    context.ordered.insert(
        context.ordered.end(),
        context.ordered2D.begin(),
        context.ordered2D.end()
    );

    std::unordered_set<int> orderedIds;
    for(const ObjectData* object : context.ordered){
        orderedIds.insert(object->id);
    }
    for(const auto& entry : project.objects){
        if(orderedIds.count(entry.first) == 0){
            error = Strings::format(
                "engineg.codegen.error.unreachable_root",
                entry.first
            );
            return false;
        }
    }

    std::unordered_set<std::string> usedMembers;
    for(const ObjectData* object : context.ordered){
        std::string name = lowerFirst(object->className) + "_";
        std::string candidate = name;
        int suffix = 2;
        while(!usedMembers.insert(candidate).second){
            candidate = lowerFirst(object->className) +
                std::to_string(suffix) + "_";
            ++suffix;
        }
        context.memberNames[object->id] = candidate;
    }

    for(const PipeData& pipe : project.engine.pipes){
        context.pipeMemberNames[pipe.id] =
            "pipe" + std::to_string(pipe.id) + "_";
    }

    return true;
}

} // namespace

bool CodeGenerator::generate(
    const Project& project,
    const std::filesystem::path& projectRoot,
    std::string& error
){
    GenerationContext context;
    if(!collectGenerationContext(
           project,
           projectRoot,
           context,
           error
       )){
        return false;
    }
    const auto& ordered = context.ordered;
    const auto& ordered3D = context.ordered3D;
    const auto& ordered2D = context.ordered2D;
    const auto& memberNames = context.memberNames;
    const auto& pipeMemberNames = context.pipeMemberNames;

    std::vector<std::pair<std::string, std::string>> files;
    for(const ObjectData* object : ordered){
        const bool root2D = object->id == project.engine.ui2D;
        files.emplace_back(
            "Classes/" + object->className + ".hpp",
            generateClassHeader(project, *object, root2D)
        );
        files.emplace_back(
            "Classes/" + object->className + ".cpp",
            generateClassSource(project, *object, root2D)
        );
    }
    files.emplace_back(
        "EngineState.hpp",
        generateEngineStateHeader(
            project,
            ordered,
            ordered3D,
            ordered2D,
            memberNames,
            pipeMemberNames
        )
    );
    files.emplace_back(
        "EngineState.cpp",
        generateEngineStateSource(project, ordered, memberNames, pipeMemberNames)
    );
    files.emplace_back(
        "EngineProperties.hpp",
        generateEnginePropertiesHeader(project)
    );
    files.emplace_back("main.cpp", generateMainSource(project));

    nlohmann::ordered_json manifest;
    manifest["generator"] = "engineg_codegen";
    manifest["version"] = 1;
    manifest["files"] = nlohmann::ordered_json::array();
    for(const auto& file : files){
        manifest["files"].push_back(file.first);
    }
    manifest["files"].push_back(".manifest.json");
    files.emplace_back(".manifest.json", manifest.dump(4, ' ', false) + "\n");

    const fs::path generatedDir = projectRoot / "Generated";
    std::error_code filesystemError;
    fs::create_directories(generatedDir / "Classes", filesystemError);
    if(filesystemError){
        error = Strings::format(
            "engineg.codegen.error.create_generated",
            filesystemError.message()
        );
        return false;
    }

    std::unordered_set<std::string> expectedFiles;
    expectedFiles.reserve(files.size());
    for(const auto& file : files){
        expectedFiles.insert(fs::path(file.first).generic_string());
    }

    // Remove only generated files that are no longer part of the manifest.
    // Leaving the rest in place keeps timestamps stable for CMake.
    fs::recursive_directory_iterator iterator(
        generatedDir,
        fs::directory_options::skip_permission_denied,
        filesystemError
    );
    const fs::recursive_directory_iterator end;
    while(!filesystemError && iterator != end){
        const fs::directory_entry& entry = *iterator;
        std::error_code entryError;
        if(entry.is_regular_file(entryError) && !entryError){
            const std::string relative = entry.path()
                .lexically_relative(generatedDir)
                .generic_string();
            if(expectedFiles.count(relative) == 0){
                fs::remove(entry.path(), filesystemError);
                if(filesystemError){
                    error = Strings::format(
                        "engineg.codegen.error.remove_stale",
                        entry.path().generic_string(),
                        filesystemError.message()
                    );
                    return false;
                }
            }
        }
        iterator.increment(filesystemError);
    }
    if(filesystemError){
        error = Strings::format(
            "engineg.codegen.error.scan_generated",
            filesystemError.message()
        );
        return false;
    }

    for(const auto& file : files){
        if(!writeText(generatedDir / file.first, file.second, error)){
            return false;
        }
    }

    return true;
}

bool CodeGenerator::generateObject(
    const Project& project,
    const std::filesystem::path& projectRoot,
    int objectId,
    std::string& error
){
    GenerationContext context;
    if(!collectGenerationContext(
           project,
           projectRoot,
           context,
           error
       )){
        return false;
    }

    const ObjectData* object = project.findObject(objectId);
    if(object == nullptr){
        error = Strings::format(
            "engineg.codegen.error.object_missing",
            objectId
        );
        return false;
    }
    if(std::find(
           context.ordered.begin(),
           context.ordered.end(),
           object
       ) == context.ordered.end()){
        error = Strings::format(
            "engineg.codegen.error.unreachable_root",
            objectId
        );
        return false;
    }

    const bool root2D = objectId == project.engine.ui2D;
    std::vector<std::pair<std::string, std::string>> files;
    files.emplace_back(
        "Classes/" + object->className + ".hpp",
        generateClassHeader(project, *object, root2D)
    );
    files.emplace_back(
        "Classes/" + object->className + ".cpp",
        generateClassSource(project, *object, root2D)
    );
    files.emplace_back(
        "EngineState.hpp",
        generateEngineStateHeader(
            project,
            context.ordered,
            context.ordered3D,
            context.ordered2D,
            context.memberNames,
            context.pipeMemberNames
        )
    );
    files.emplace_back(
        "EngineState.cpp",
        generateEngineStateSource(
            project,
            context.ordered,
            context.memberNames,
            context.pipeMemberNames
        )
    );

    const fs::path generatedDir = projectRoot / "Generated";
    std::error_code filesystemError;
    fs::create_directories(generatedDir / "Classes", filesystemError);
    if(filesystemError){
        error = Strings::format(
            "engineg.codegen.error.create_generated",
            filesystemError.message()
        );
        return false;
    }
    for(const auto& file : files){
        if(!writeText(generatedDir / file.first, file.second, error)){
            return false;
        }
    }
    return true;
}

} // namespace editor
