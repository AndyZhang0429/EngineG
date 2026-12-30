#define GLM_FORCE_DEPTH_ZERO_TO_ONE

#include "Engine.hpp"

#include "ImageOpShaderData.hpp"
#include "animation/AnimationRuntime.hpp"
#include "audio/AudioSystem.hpp"
#include "audio/AudioAcoustics.hpp"
#include "objects/BasicObject.hpp"
#include "objects/BasicObject2D.hpp"
#include "objects/Canvas.hpp"
#include "objects/properties/AcousticProp.hpp"
#include "objects/properties/AudioEmitterProp.hpp"
#include "objects/properties/AudioSource2DProp.hpp"
#include "objects/properties/Camera.hpp"
#include "objects/properties/GraphicPipeInput.hpp"
#include "objects/properties/ParticleSystemProp.hpp"
#include "objects/properties/ParticleSystem2DProp.hpp"
#include "objects/properties/Rect2D.hpp"
#include "objects/properties/Light.hpp"
#include "objects/properties/Mesh.hpp"
#include "objects/properties/RecorderProp.hpp"
#include "objects/properties/Shader.hpp"
#include "objects/properties/SpriteProp.hpp"
#include "objects/properties/SvgProp.hpp"
#include "objects/properties/SvgRasterizer.hpp"
#include "objects/properties/Text3DProp.hpp"
#include "objects/properties/TextProp.hpp"
#include "objects/properties/VideoProp.hpp"
#include "text/TextSystem.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <optional>
#include <exception>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#include <stb/stb_image.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <nlohmann/json.hpp>

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

namespace {

std::filesystem::path& globalAssetRoot(){
    static std::filesystem::path root;
    return root;
}

constexpr uint32_t kFramesInFlight = 2;
constexpr uint32_t kMaxLights = 8;
// Material texture slots per role. The built-in shaders declare three
// texture2D arrays of this size and share one sampler at binding 5.
constexpr uint32_t kMaxTextures = Engine::materialTextureLimit;
constexpr uint32_t kSkyboxEnvironmentSize = 256;
constexpr const char* kValidationLayerName = "VK_LAYER_KHRONOS_validation";

float srgbToLinear(float value){
    if(value <= 0.04045f){
        return value / 12.92f;
    }
    return std::pow((value + 0.055f) / 1.055f, 2.4f);
}

bool isBgra8Format(VkFormat format){
    return format == VK_FORMAT_B8G8R8A8_UNORM ||
        format == VK_FORMAT_B8G8R8A8_SRGB ||
        format == VK_FORMAT_B8G8R8A8_SNORM;
}

bool isSrgbFormat(VkFormat format){
    return format == VK_FORMAT_R8G8B8A8_SRGB ||
        format == VK_FORMAT_B8G8R8A8_SRGB;
}

bool isRgba8OrBgra8Format(VkFormat format){
    return format == VK_FORMAT_R8G8B8A8_UNORM ||
        format == VK_FORMAT_R8G8B8A8_SRGB ||
        format == VK_FORMAT_R8G8B8A8_SNORM ||
        format == VK_FORMAT_B8G8R8A8_UNORM ||
        format == VK_FORMAT_B8G8R8A8_SRGB ||
        format == VK_FORMAT_B8G8R8A8_SNORM;
}

struct ImageOpPushConstants {
    float color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float factor = 0.5f;
    int op = 0;
    int channel = 0;
    int pad = 0;
};

struct SkyboxPushConstants {
    glm::mat4 inverseViewProjection;
    glm::vec4 cameraPosition;
    glm::ivec4 timeVariant;
    glm::vec4 clearColor;
};

static_assert(
    sizeof(SkyboxPushConstants) == 112,
    "Skybox push constant layout must match skybox shaders"
);

bool isImageToolNodeKind(PipelineMappingNodeKind kind){
    switch(kind){
        case PipelineMappingNodeKind::Invert:
        case PipelineMappingNodeKind::Blend:
        case PipelineMappingNodeKind::Split:
        case PipelineMappingNodeKind::Copy:
        case PipelineMappingNodeKind::ColorSource:
        case PipelineMappingNodeKind::ImageSource:
            return true;
        default:
            return false;
    }
}

PipelineMappingNodeKind effectiveMappingNodeKind(
    const PipelineMappingNode& node
){
    // Older generated projects omitted kind for canvas nodes.
    if(node.kind == PipelineMappingNodeKind::Camera &&
       node.object2D != nullptr && node.object3D == nullptr){
        return PipelineMappingNodeKind::Canvas;
    }
    return node.kind;
}

void appendImageOutputPorts(
    PipelineMappingNodeKind kind,
    std::vector<std::string>& ports
){
    switch(kind){
        case PipelineMappingNodeKind::Camera:
        case PipelineMappingNodeKind::Invert:
        case PipelineMappingNodeKind::Blend:
        case PipelineMappingNodeKind::ColorSource:
        case PipelineMappingNodeKind::ImageSource:
            ports.push_back("image");
            break;
        case PipelineMappingNodeKind::Split:
            ports.push_back("r");
            ports.push_back("g");
            ports.push_back("b");
            break;
        case PipelineMappingNodeKind::Copy:
            ports.push_back("image1");
            ports.push_back("image2");
            break;
        case PipelineMappingNodeKind::Canvas:
        case PipelineMappingNodeKind::ValueSource:
            break;
    }
}

bool mappingGraphUsesImageTools(const PipelineMappingGraph& graph){
    for(const PipelineMappingLink& link : graph.links){
        if(!link.dynamic ||
           link.kind != PipelineMappingPortKind::Image){
            continue;
        }
        if(link.from < 0 || link.to < 0 ||
           static_cast<std::size_t>(link.from) >= graph.nodes.size() ||
           static_cast<std::size_t>(link.to) >= graph.nodes.size()){
            continue;
        }
        const PipelineMappingNodeKind sourceKind =
            effectiveMappingNodeKind(graph.nodes[static_cast<std::size_t>(link.from)]);
        const PipelineMappingNodeKind targetKind =
            effectiveMappingNodeKind(graph.nodes[static_cast<std::size_t>(link.to)]);
        if(isImageToolNodeKind(sourceKind) ||
           isImageToolNodeKind(targetKind)){
            return true;
        }
    }
    return false;
}


enum class TextureRole {
    Albedo,
    Normal,
    Orm
};

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec2 uv;
};

static_assert(sizeof(Vertex) == 32, "Vertex layout must be tightly packed");

struct GpuInfluenceRange {
    uint32_t first = 0;
    uint32_t count = 0;
};

static_assert(sizeof(GpuInfluenceRange) == 8, "Influence range layout must be tightly packed");

struct GpuInfluence {
    uint32_t bone = 0;
    float weight = 0.0f;
};

static_assert(sizeof(GpuInfluence) == 8, "Influence layout must be tightly packed");

struct CameraUniform {
    glm::mat4 viewProjection;
    glm::vec4 cameraPosition;
    glm::vec4 skyboxAmbient;
};

struct PushConstants {
    glm::mat4 model;
    glm::vec4 color;
    glm::ivec4 material;
    glm::vec4 materialParams;
    glm::vec4 reflectionColor;
};

struct GpuLight {
    glm::vec4 positionOrDirection;
    glm::vec4 colorAndIntensity;
    glm::vec4 params;
};

struct LightUniform {
    glm::vec4 lightCount;
    GpuLight lights[kMaxLights];
};

struct RtTriangle {
    glm::vec4 p0;
    glm::vec4 p1;
    glm::vec4 p2;
    glm::vec4 n0;
    glm::vec4 n1;
    glm::vec4 n2;
    glm::vec4 uv0;
    glm::vec4 uv1;
    glm::vec4 uv2;
    glm::ivec4 material;
};

struct RtMaterial {
    glm::vec4 baseColor;
    glm::vec4 reflectionColor;
    glm::vec4 params;
    glm::vec4 optical;
    glm::ivec4 textures;
};

struct RtPushConstants {
    glm::ivec4 counts;
    glm::vec4 resolution;
    glm::ivec4 skyboxMode;
    glm::vec4 clearColor;
};

struct UiPushConstants {
    glm::vec4 rect;
    glm::vec4 color;
    glm::vec4 uv;
};

struct Particle3DVertex {
    glm::vec4 color;
    glm::vec3 center;
    glm::vec2 corner;
    glm::vec2 uv;
    float size;
};

struct Particle3DPushConstants {
    glm::vec4 cameraRight;
    glm::vec4 cameraUp;
};

static_assert(sizeof(Particle3DVertex) == 48, "Particle vertex layout must match the shader");
static_assert(offsetof(Particle3DVertex, center) == 16, "Particle center offset");
static_assert(offsetof(Particle3DVertex, corner) == 28, "Particle corner offset");
static_assert(offsetof(Particle3DVertex, uv) == 36, "Particle UV offset");
static_assert(offsetof(Particle3DVertex, size) == 44, "Particle size offset");

static_assert(sizeof(CameraUniform) == 96, "Camera uniform layout must match the shader");
static_assert(sizeof(PushConstants) <= 128, "Push constant block exceeds the guaranteed size");
static_assert(sizeof(GpuLight) == 48, "Light layout must match the shader");
static_assert(sizeof(LightUniform) == 16 + 48 * kMaxLights, "Light uniform layout must match the shader");
static_assert(sizeof(RtTriangle) == 160, "Ray tracing triangle layout must match the shader");
static_assert(sizeof(RtMaterial) == 80, "Ray tracing material layout must match the shader");
static_assert(sizeof(RtPushConstants) == 64, "Ray tracing push constant layout must match the shader");

struct QueueFamilyIndices {
    uint32_t graphics = std::numeric_limits<uint32_t>::max();
    uint32_t present = std::numeric_limits<uint32_t>::max();

    bool complete() const{
        return graphics != std::numeric_limits<uint32_t>::max() && present != std::numeric_limits<uint32_t>::max();
    }
};

static int toGlfwKey(Engine::Key key){
    switch(key){
        case Engine::Key::Space: return GLFW_KEY_SPACE;
        case Engine::Key::Apostrophe: return GLFW_KEY_APOSTROPHE;
        case Engine::Key::Comma: return GLFW_KEY_COMMA;
        case Engine::Key::Minus: return GLFW_KEY_MINUS;
        case Engine::Key::Period: return GLFW_KEY_PERIOD;
        case Engine::Key::Slash: return GLFW_KEY_SLASH;
        case Engine::Key::Digit0: return GLFW_KEY_0;
        case Engine::Key::Digit1: return GLFW_KEY_1;
        case Engine::Key::Digit2: return GLFW_KEY_2;
        case Engine::Key::Digit3: return GLFW_KEY_3;
        case Engine::Key::Digit4: return GLFW_KEY_4;
        case Engine::Key::Digit5: return GLFW_KEY_5;
        case Engine::Key::Digit6: return GLFW_KEY_6;
        case Engine::Key::Digit7: return GLFW_KEY_7;
        case Engine::Key::Digit8: return GLFW_KEY_8;
        case Engine::Key::Digit9: return GLFW_KEY_9;
        case Engine::Key::Semicolon: return GLFW_KEY_SEMICOLON;
        case Engine::Key::Equal: return GLFW_KEY_EQUAL;
        case Engine::Key::A: return GLFW_KEY_A;
        case Engine::Key::B: return GLFW_KEY_B;
        case Engine::Key::C: return GLFW_KEY_C;
        case Engine::Key::D: return GLFW_KEY_D;
        case Engine::Key::E: return GLFW_KEY_E;
        case Engine::Key::F: return GLFW_KEY_F;
        case Engine::Key::G: return GLFW_KEY_G;
        case Engine::Key::H: return GLFW_KEY_H;
        case Engine::Key::I: return GLFW_KEY_I;
        case Engine::Key::J: return GLFW_KEY_J;
        case Engine::Key::K: return GLFW_KEY_K;
        case Engine::Key::L: return GLFW_KEY_L;
        case Engine::Key::M: return GLFW_KEY_M;
        case Engine::Key::N: return GLFW_KEY_N;
        case Engine::Key::O: return GLFW_KEY_O;
        case Engine::Key::P: return GLFW_KEY_P;
        case Engine::Key::Q: return GLFW_KEY_Q;
        case Engine::Key::R: return GLFW_KEY_R;
        case Engine::Key::S: return GLFW_KEY_S;
        case Engine::Key::T: return GLFW_KEY_T;
        case Engine::Key::U: return GLFW_KEY_U;
        case Engine::Key::V: return GLFW_KEY_V;
        case Engine::Key::W: return GLFW_KEY_W;
        case Engine::Key::X: return GLFW_KEY_X;
        case Engine::Key::Y: return GLFW_KEY_Y;
        case Engine::Key::Z: return GLFW_KEY_Z;
        case Engine::Key::LeftBracket: return GLFW_KEY_LEFT_BRACKET;
        case Engine::Key::Backslash: return GLFW_KEY_BACKSLASH;
        case Engine::Key::RightBracket: return GLFW_KEY_RIGHT_BRACKET;
        case Engine::Key::GraveAccent: return GLFW_KEY_GRAVE_ACCENT;
        case Engine::Key::World1: return GLFW_KEY_WORLD_1;
        case Engine::Key::World2: return GLFW_KEY_WORLD_2;
        case Engine::Key::Escape: return GLFW_KEY_ESCAPE;
        case Engine::Key::Enter: return GLFW_KEY_ENTER;
        case Engine::Key::Tab: return GLFW_KEY_TAB;
        case Engine::Key::Backspace: return GLFW_KEY_BACKSPACE;
        case Engine::Key::Insert: return GLFW_KEY_INSERT;
        case Engine::Key::Delete: return GLFW_KEY_DELETE;
        case Engine::Key::Right: return GLFW_KEY_RIGHT;
        case Engine::Key::Left: return GLFW_KEY_LEFT;
        case Engine::Key::Down: return GLFW_KEY_DOWN;
        case Engine::Key::Up: return GLFW_KEY_UP;
        case Engine::Key::PageUp: return GLFW_KEY_PAGE_UP;
        case Engine::Key::PageDown: return GLFW_KEY_PAGE_DOWN;
        case Engine::Key::Home: return GLFW_KEY_HOME;
        case Engine::Key::End: return GLFW_KEY_END;
        case Engine::Key::CapsLock: return GLFW_KEY_CAPS_LOCK;
        case Engine::Key::ScrollLock: return GLFW_KEY_SCROLL_LOCK;
        case Engine::Key::NumLock: return GLFW_KEY_NUM_LOCK;
        case Engine::Key::PrintScreen: return GLFW_KEY_PRINT_SCREEN;
        case Engine::Key::Pause: return GLFW_KEY_PAUSE;
        case Engine::Key::F1: return GLFW_KEY_F1;
        case Engine::Key::F2: return GLFW_KEY_F2;
        case Engine::Key::F3: return GLFW_KEY_F3;
        case Engine::Key::F4: return GLFW_KEY_F4;
        case Engine::Key::F5: return GLFW_KEY_F5;
        case Engine::Key::F6: return GLFW_KEY_F6;
        case Engine::Key::F7: return GLFW_KEY_F7;
        case Engine::Key::F8: return GLFW_KEY_F8;
        case Engine::Key::F9: return GLFW_KEY_F9;
        case Engine::Key::F10: return GLFW_KEY_F10;
        case Engine::Key::F11: return GLFW_KEY_F11;
        case Engine::Key::F12: return GLFW_KEY_F12;
        case Engine::Key::F13: return GLFW_KEY_F13;
        case Engine::Key::F14: return GLFW_KEY_F14;
        case Engine::Key::F15: return GLFW_KEY_F15;
        case Engine::Key::F16: return GLFW_KEY_F16;
        case Engine::Key::F17: return GLFW_KEY_F17;
        case Engine::Key::F18: return GLFW_KEY_F18;
        case Engine::Key::F19: return GLFW_KEY_F19;
        case Engine::Key::F20: return GLFW_KEY_F20;
        case Engine::Key::F21: return GLFW_KEY_F21;
        case Engine::Key::F22: return GLFW_KEY_F22;
        case Engine::Key::F23: return GLFW_KEY_F23;
        case Engine::Key::F24: return GLFW_KEY_F24;
        case Engine::Key::F25: return GLFW_KEY_F25;
        case Engine::Key::Keypad0: return GLFW_KEY_KP_0;
        case Engine::Key::Keypad1: return GLFW_KEY_KP_1;
        case Engine::Key::Keypad2: return GLFW_KEY_KP_2;
        case Engine::Key::Keypad3: return GLFW_KEY_KP_3;
        case Engine::Key::Keypad4: return GLFW_KEY_KP_4;
        case Engine::Key::Keypad5: return GLFW_KEY_KP_5;
        case Engine::Key::Keypad6: return GLFW_KEY_KP_6;
        case Engine::Key::Keypad7: return GLFW_KEY_KP_7;
        case Engine::Key::Keypad8: return GLFW_KEY_KP_8;
        case Engine::Key::Keypad9: return GLFW_KEY_KP_9;
        case Engine::Key::KeypadDecimal: return GLFW_KEY_KP_DECIMAL;
        case Engine::Key::KeypadDivide: return GLFW_KEY_KP_DIVIDE;
        case Engine::Key::KeypadMultiply: return GLFW_KEY_KP_MULTIPLY;
        case Engine::Key::KeypadSubtract: return GLFW_KEY_KP_SUBTRACT;
        case Engine::Key::KeypadAdd: return GLFW_KEY_KP_ADD;
        case Engine::Key::KeypadEnter: return GLFW_KEY_KP_ENTER;
        case Engine::Key::KeypadEqual: return GLFW_KEY_KP_EQUAL;
        case Engine::Key::LeftShift: return GLFW_KEY_LEFT_SHIFT;
        case Engine::Key::LeftControl: return GLFW_KEY_LEFT_CONTROL;
        case Engine::Key::LeftAlt: return GLFW_KEY_LEFT_ALT;
        case Engine::Key::LeftSuper: return GLFW_KEY_LEFT_SUPER;
        case Engine::Key::RightShift: return GLFW_KEY_RIGHT_SHIFT;
        case Engine::Key::RightControl: return GLFW_KEY_RIGHT_CONTROL;
        case Engine::Key::RightAlt: return GLFW_KEY_RIGHT_ALT;
        case Engine::Key::RightSuper: return GLFW_KEY_RIGHT_SUPER;
        case Engine::Key::Menu: return GLFW_KEY_MENU;
    }

    return GLFW_KEY_UNKNOWN;
}

static int toGlfwMouseButton(Engine::MouseButton button){
    switch(button){
        case Engine::MouseButton::Left: return GLFW_MOUSE_BUTTON_LEFT;
        case Engine::MouseButton::Middle: return GLFW_MOUSE_BUTTON_MIDDLE;
        case Engine::MouseButton::Right: return GLFW_MOUSE_BUTTON_RIGHT;
    }

    return GLFW_MOUSE_BUTTON_LEFT;
}

void checkVk(VkResult result, const char* operation){
    if(result != VK_SUCCESS){
        throw std::runtime_error(
            std::string("Vulkan call failed: ") + operation + " (" + std::to_string(static_cast<int>(result)) + ")"
        );
    }
}

VkDeviceSize alignUp(VkDeviceSize value, VkDeviceSize alignment){
    if(alignment == 0){
        return value;
    }

    return ((value + alignment - 1) / alignment) * alignment;
}

class ShaderJsonReader {
    public:
        explicit ShaderJsonReader(const std::string& text) : text_(text){}

        std::unordered_map<std::string, std::string> parse(){
            std::unordered_map<std::string, std::string> values;

            skipWhitespace();
            expect('{', "expected '{'");

            skipWhitespace();

            if(consume('}')){
                finish();
                return values;
            }

            while(true){
                skipWhitespace();
                const std::string key = parseString();

                skipWhitespace();
                expect(':', "expected ':'");
                skipWhitespace();

                values[key] = parseString();

                skipWhitespace();

                if(consume('}')){
                    break;
                }

                expect(',', "expected ',' or '}'");
            }

            finish();
            return values;
        }

    private:
        void skipWhitespace(){
            while(position_ < text_.size()){
                const char value = text_[position_];

                if(value != ' ' && value != '\t' && value != '\r' && value != '\n'){
                    break;
                }

                ++position_;
            }
        }

        bool consume(char expected){
            if(position_ < text_.size() && text_[position_] == expected){
                ++position_;
                return true;
            }

            return false;
        }

        void expect(char expected, const char* message){
            if(!consume(expected)){
                fail(message);
            }
        }

        std::string parseString(){
            expect('"', "expected a string");

            std::string value;

            while(position_ < text_.size()){
                const char character = text_[position_++];

                if(character == '"'){
                    return value;
                }

                if(character != '\\'){
                    if(static_cast<unsigned char>(character) < 0x20){
                        fail("unescaped control character");
                    }

                    value += character;
                    continue;
                }

                if(position_ >= text_.size()){
                    fail("unterminated escape sequence");
                }

                const char escaped = text_[position_++];

                switch(escaped){
                    case '"': value += '"'; break;
                    case '\\': value += '\\'; break;
                    case '/': value += '/'; break;
                    case 'b': value += '\b'; break;
                    case 'f': value += '\f'; break;
                    case 'n': value += '\n'; break;
                    case 'r': value += '\r'; break;
                    case 't': value += '\t'; break;
                    default: fail("unsupported escape sequence");
                }
            }

            fail("unterminated string");
            return {};
        }

        void finish(){
            skipWhitespace();

            if(position_ != text_.size()){
                fail("unexpected trailing characters");
            }
        }

        [[noreturn]] void fail(const char* message) const{
            throw std::runtime_error(
                std::string("Invalid shader JSON at byte ") + std::to_string(position_) + ": " + message
            );
        }

        const std::string& text_;
        size_t position_ = 0;
};

std::string escapeJsonString(const std::string& value){
    std::string escaped;
    escaped.reserve(value.size());

    for(char character : value){
        switch(character){
            case '"': escaped += "\\\""; break;
            case '\\': escaped += "\\\\"; break;
            case '\b': escaped += "\\b"; break;
            case '\f': escaped += "\\f"; break;
            case '\n': escaped += "\\n"; break;
            case '\r': escaped += "\\r"; break;
            case '\t': escaped += "\\t"; break;
            default: {
                const unsigned char byte = static_cast<unsigned char>(character);

                if(byte < 0x20){
                    const char hexDigits[] = "0123456789abcdef";
                    escaped += "\\u00";
                    escaped += hexDigits[(byte >> 4) & 0x0F];
                    escaped += hexDigits[byte & 0x0F];
                }else{
                    escaped += character;
                }

                break;
            }
        }
    }

    return escaped;
}

struct ShaderConfig {
    std::string name;
    std::string vertexFile;
    std::string fragmentFile;
    std::string skinVertexFile;
    std::string skinFragmentFile;
    // Optional compute shader used by cameras when ray tracing. It implements
    // the same descriptor/push-constant interface as rt.comp.
    std::string raytracingFile;
    std::filesystem::path vertexPath;
    std::filesystem::path fragmentPath;
    std::filesystem::path skinVertexPath;
    std::filesystem::path skinFragmentPath;
    std::filesystem::path raytracingPath;

    bool hasSkinning() const{
        return !skinVertexFile.empty() && !skinVertexPath.empty();
    }

    bool hasRasterShader() const{
        return !vertexFile.empty() && !fragmentFile.empty();
    }

    bool hasRayTracingShader() const{
        return !raytracingFile.empty();
    }

    static ShaderConfig fromJson(const std::string& text){
        const std::unordered_map<std::string, std::string> values = ShaderJsonReader(text).parse();

        const auto vertex = values.find("vertex");
        const auto fragment = values.find("fragment");
        const auto skinVertex = values.find("skinVertex");
        const auto skinFragment = values.find("skinFragment");
        const auto raytracing = values.find("shader");

        ShaderConfig config{};
        const bool hasVertex = vertex != values.end() && !vertex->second.empty();
        const bool hasFragment = fragment != values.end() && !fragment->second.empty();
        const bool hasRaytracing = raytracing != values.end() &&
            !raytracing->second.empty();
        if(hasVertex != hasFragment){
            throw std::runtime_error(
                "Shader config JSON must declare both 'vertex' and 'fragment'"
            );
        }
        if(!hasVertex && !hasRaytracing){
            throw std::runtime_error(
                "Shader config JSON must declare 'vertex'/'fragment' or 'shader'"
            );
        }
        if((skinVertex != values.end() || skinFragment != values.end()) &&
           !hasVertex){
            throw std::runtime_error(
                "Shader config JSON skinning requires 'vertex' and 'fragment'"
            );
        }

        if(hasVertex){
            config.vertexFile = vertex->second;
            config.fragmentFile = fragment->second;
        }
        if(hasRaytracing){
            config.raytracingFile = raytracing->second;
        }

        if(skinVertex != values.end()){
            config.skinVertexFile = skinVertex->second;
        }

        if(skinFragment != values.end()){
            config.skinFragmentFile = skinFragment->second;
        }

        return config;
    }

    std::string toJson() const{
        std::string result = "{\n";
        bool first = true;
        const auto append = [&](const char* key, const std::string& value){
            if(value.empty()){
                return;
            }
            if(!first){
                result += ",\n";
            }
            first = false;
            result += "    \"";
            result += key;
            result += "\": \"";
            result += escapeJsonString(value);
            result += "\"";
        };
        append("vertex", vertexFile);
        append("fragment", fragmentFile);

        if(!skinVertexFile.empty()){
            append("skinVertex", skinVertexFile);
        }

        if(!skinFragmentFile.empty()){
            append("skinFragment", skinFragmentFile);
        }

        append("shader", raytracingFile);
        result += "\n}";
        return result;
    }

    void save(const std::filesystem::path& path) const{
        std::ofstream file(path, std::ios::binary | std::ios::trunc);

        if(!file){
            throw std::runtime_error("Failed to open shader config for writing: " + path.string());
        }

        file << toJson() << '\n';
    }
};

std::filesystem::path findShaderDirectory(){
    std::filesystem::path directory = std::filesystem::current_path();

    for(int depth = 0; depth < 6; ++depth){
        const std::filesystem::path candidate = directory / "assets" / "shaders";

        if(std::filesystem::is_directory(candidate)){
            return candidate;
        }

        if(!directory.has_parent_path()){
            break;
        }

        directory = directory.parent_path();
    }

    throw std::runtime_error("Shader directory 'assets/shaders' was not found");
}

std::filesystem::path resolveShaderPath(const std::filesystem::path& configPath, const std::string& value){
    std::filesystem::path path(value);

    if(path.is_relative()){
        path = configPath.parent_path() / path;
    }

    path = path.lexically_normal();

    if(!std::filesystem::is_regular_file(path)){
        throw std::runtime_error("Shader file not found: " + path.string());
    }

    return path;
}

std::vector<uint32_t> readSpirv(const std::filesystem::path& path){
    std::ifstream file(path, std::ios::binary | std::ios::ate);

    if(!file){
        throw std::runtime_error("Failed to open shader file: " + path.string());
    }

    const std::streamsize size = file.tellg();

    if(size <= 0 || size % 4 != 0){
        throw std::runtime_error("Shader file is empty or not SPIR-V aligned: " + path.string());
    }

    file.seekg(0, std::ios::beg);

    std::vector<uint32_t> code(static_cast<size_t>(size) / sizeof(uint32_t));

    if(!file.read(reinterpret_cast<char*>(code.data()), size)){
        throw std::runtime_error("Failed to read shader file: " + path.string());
    }

    return code;
}

void glfwErrorCallback(int code, const char* description){
    std::fprintf(stderr, "[glfw] error %d: %s\n", code, description);
}

VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT type,
    const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
    void* userData
){
    (void)type;
    (void)userData;

    if(severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT){
        std::fprintf(stderr, "[vulkan] %s\n", callbackData->pMessage);
    }

    return VK_FALSE;
}

glm::quat toQuaternion(const Vec4& value){
    const glm::quat rotation(
        static_cast<float>(value.w),
        static_cast<float>(value.x),
        static_cast<float>(value.y),
        static_cast<float>(value.z)
    );

    if(glm::length(rotation) > 1.0e-6f){
        return glm::normalize(rotation);
    }

    return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
}

glm::mat4 toMatrix(const Transform& transform){
    glm::mat4 matrix = glm::translate(
        glm::mat4(1.0f),
        glm::vec3(
            static_cast<float>(transform.translate.x),
            static_cast<float>(transform.translate.y),
            static_cast<float>(transform.translate.z)
        )
    );

    matrix *= glm::mat4_cast(toQuaternion(transform.rotate));
    matrix = glm::scale(
        matrix,
        glm::vec3(
            static_cast<float>(transform.scale.x),
            static_cast<float>(transform.scale.y),
            static_cast<float>(transform.scale.z)
        )
    );

    return matrix;
}

std::array<float, 3> toFloat3(const glm::vec3& value){
    return {value.x, value.y, value.z};
}

void setAudioSourceTransform(
    AudioSourceDesc& desc,
    const glm::mat4& worldMatrix
){
    const glm::vec3 position = glm::vec3(worldMatrix[3]);
    glm::vec3 forward = glm::mat3(worldMatrix) * glm::vec3(0.0f, 0.0f, -1.0f);
    glm::vec3 up = glm::mat3(worldMatrix) * glm::vec3(0.0f, 1.0f, 0.0f);
    if(glm::length(forward) > 1.0e-6f){
        forward = glm::normalize(forward);
    }else{
        forward = glm::vec3(0.0f, 0.0f, -1.0f);
    }
    if(glm::length(up) > 1.0e-6f){
        up = glm::normalize(up);
    }else{
        up = glm::vec3(0.0f, 1.0f, 0.0f);
    }
    desc.position = toFloat3(position);
    desc.forward = toFloat3(forward);
    desc.up = toFloat3(up);
}

void appendAcousticTriangle(
    std::vector<AudioAcousticTriangle>& triangles,
    const void* object,
    const AcousticProp& prop,
    const glm::vec3& a,
    const glm::vec3& b,
    const glm::vec3& c
){
    const glm::vec3 normal = glm::cross(b - a, c - a);
    if(glm::dot(normal, normal) <= 1.0e-12f){
        return;
    }
    AudioAcousticTriangle triangle;
    triangle.object = object;
    triangle.p0 = toFloat3(a);
    triangle.p1 = toFloat3(b);
    triangle.p2 = toFloat3(c);
    for(std::size_t band = 0; band < 3; ++band){
        triangle.absorption[band] = std::clamp(prop.absorption[band], 0.0f, 1.0f);
        triangle.transmission[band] = std::clamp(prop.transmission[band], 0.0f, 1.0f);
    }
    triangle.scattering = std::clamp(prop.scattering, 0.0f, 1.0f);
    triangles.push_back(triangle);
}

void appendAcousticBox(
    std::vector<AudioAcousticTriangle>& triangles,
    const void* object,
    const AcousticProp& prop,
    const glm::vec3& center,
    const glm::vec3& halfExtents,
    const glm::mat4& worldMatrix
){
    glm::vec3 corners[8];
    for(int index = 0; index < 8; ++index){
        const glm::vec3 local(
            center.x + ((index & 1) != 0 ? halfExtents.x : -halfExtents.x),
            center.y + ((index & 2) != 0 ? halfExtents.y : -halfExtents.y),
            center.z + ((index & 4) != 0 ? halfExtents.z : -halfExtents.z)
        );
        corners[index] = glm::vec3(worldMatrix * glm::vec4(local, 1.0f));
    }
    static const int faces[12][3] = {
        {0, 2, 1}, {1, 2, 3},
        {4, 5, 6}, {5, 7, 6},
        {0, 1, 4}, {1, 5, 4},
        {2, 6, 3}, {3, 6, 7},
        {0, 4, 2}, {2, 4, 6},
        {1, 3, 5}, {3, 7, 5}
    };
    for(const auto& face : faces){
        appendAcousticTriangle(
            triangles,
            object,
            prop,
            corners[face[0]],
            corners[face[1]],
            corners[face[2]]
        );
    }
}

struct AudioCollectState {
    AudioSceneSnapshot* snapshot = nullptr;
    int recorderCount = 0;
    bool collectGeometry = false;
};

void collectAudioGeometry(
    BasicObject* object,
    const glm::mat4& worldMatrix,
    AudioCollectState& state
){
    if(!state.collectGeometry){
        return;
    }
    AcousticProp* acoustic = dynamic_cast<AcousticProp*>(object);
    if(acoustic == nullptr || !acoustic->enabled){
        return;
    }
    std::vector<AudioAcousticTriangle>& triangles = state.snapshot->triangles;
    if(triangles.size() >= 200000){
        return;
    }
    const bool hasMesh = [&]() -> bool {
        if(acoustic->geometry == AcousticProp::Geometry::Box){
            return false;
        }
        MeshProp* meshProp = dynamic_cast<MeshProp*>(object);
        if(meshProp == nullptr){
            return false;
        }
        return !meshProp->mesh.vertices.empty() && !meshProp->mesh.faces.empty();
    }();
    if(!hasMesh){
        appendAcousticBox(
            triangles,
            object,
            *acoustic,
            glm::vec3(0.0f),
            glm::vec3(0.5f),
            worldMatrix
        );
        return;
    }
    MeshProp* meshProp = dynamic_cast<MeshProp*>(object);
    const Mesh& mesh = meshProp->mesh;
    if(mesh.skeleton.has_value()){
        // Skinned meshes use their local bind-pose bounds as an acoustic proxy.
        glm::vec3 minimum(std::numeric_limits<float>::max());
        glm::vec3 maximum(std::numeric_limits<float>::lowest());
        for(const Vec3& vertex : mesh.vertices){
            const glm::vec3 point(
                static_cast<float>(vertex.x),
                static_cast<float>(vertex.y),
                static_cast<float>(vertex.z)
            );
            minimum = glm::min(minimum, point);
            maximum = glm::max(maximum, point);
        }
        const glm::vec3 center = (minimum + maximum) * 0.5f;
        const glm::vec3 halfExtents = glm::max((maximum - minimum) * 0.5f, glm::vec3(0.001f));
        appendAcousticBox(triangles, object, *acoustic, center, halfExtents, worldMatrix);
        return;
    }
    for(const Face& face : mesh.faces){
        if(face.v1 >= mesh.vertices.size() ||
           face.v2 >= mesh.vertices.size() ||
           face.v3 >= mesh.vertices.size()){
            continue;
        }
        const Vec3& v1 = mesh.vertices[face.v1];
        const Vec3& v2 = mesh.vertices[face.v2];
        const Vec3& v3 = mesh.vertices[face.v3];
        const glm::vec3 a = glm::vec3(worldMatrix * glm::vec4(
            static_cast<float>(v1.x), static_cast<float>(v1.y), static_cast<float>(v1.z), 1.0f));
        const glm::vec3 b = glm::vec3(worldMatrix * glm::vec4(
            static_cast<float>(v2.x), static_cast<float>(v2.y), static_cast<float>(v2.z), 1.0f));
        const glm::vec3 c = glm::vec3(worldMatrix * glm::vec4(
            static_cast<float>(v3.x), static_cast<float>(v3.y), static_cast<float>(v3.z), 1.0f));
        appendAcousticTriangle(triangles, object, *acoustic, a, b, c);
        if(triangles.size() >= 200000){
            break;
        }
    }
}

void collectAudio3D(
    BasicObject* object,
    const glm::mat4& parentMatrix,
    AudioCollectState& state
){
    if(object == nullptr || object->hidden){
        return;
    }
    const glm::mat4 worldMatrix = parentMatrix * toMatrix(object->transform);
    AudioSceneSnapshot& snapshot = *state.snapshot;

    if(RecorderProp* recorder = dynamic_cast<RecorderProp*>(object)){
        (void)recorder;
        ++state.recorderCount;
        if(state.recorderCount == 1){
            snapshot.listener.valid = true;
            snapshot.listener.object = object;
            AudioSourceDesc transform;
            setAudioSourceTransform(transform, worldMatrix);
            snapshot.listener.position = transform.position;
            snapshot.listener.forward = transform.forward;
            snapshot.listener.up = transform.up;
        }
    }

    if(AudioEmitterProp* emitter = dynamic_cast<AudioEmitterProp*>(object)){
        AudioSourceDesc desc;
        desc.owner = emitter;
        desc.object = object;
        desc.spatial = true;
        desc.clip = emitter->clip;
        desc.autoplay = emitter->autoplay;
        desc.loop = emitter->loop;
        desc.volume = emitter->volume;
        desc.pitch = emitter->pitch;
        desc.attenuationModel = static_cast<int>(emitter->attenuationModel);
        desc.minDistance = emitter->minDistance;
        desc.maxDistance = emitter->maxDistance;
        desc.rolloff = emitter->rolloff;
        desc.innerAngle = emitter->innerAngle;
        desc.outerAngle = emitter->outerAngle;
        desc.outerGain = emitter->outerGain;
        desc.doppler = emitter->doppler;
        desc.occlusion = emitter->occlusion;
        desc.reflections = emitter->reflections;
        setAudioSourceTransform(desc, worldMatrix);
        snapshot.sources.push_back(std::move(desc));
    }

    collectAudioGeometry(object, worldMatrix, state);

    for(BasicObject* child : object->const_children){
        collectAudio3D(child, worldMatrix, state);
    }
    for(BasicObject* child : object->dynamic_children){
        collectAudio3D(child, worldMatrix, state);
    }
}

void collectAudio2D(
    BasicObject2D* object,
    AudioSceneSnapshot& snapshot
){
    if(object == nullptr || object->hidden){
        return;
    }
    if(AudioSource2DProp* source = dynamic_cast<AudioSource2DProp*>(object)){
        AudioSourceDesc desc;
        desc.owner = source;
        desc.object = object;
        desc.spatial = false;
        desc.clip = source->clip;
        desc.autoplay = source->autoplay;
        desc.loop = source->loop;
        desc.volume = source->volume;
        desc.pitch = source->pitch;
        desc.pan = source->pan;
        snapshot.sources.push_back(std::move(desc));
    }
    for(BasicObject2D* child : object->const_children){
        collectAudio2D(child, snapshot);
    }
    for(BasicObject2D* child : object->dynamic_children){
        collectAudio2D(child, snapshot);
    }
}

std::filesystem::path audioAssetRoot(const std::string& imageAssetRoot){
    if(!globalAssetRoot().empty()){
        return globalAssetRoot();
    }
    if(!imageAssetRoot.empty()){
        return std::filesystem::u8path(imageAssetRoot) / "Assets";
    }
    std::error_code error;
    const std::filesystem::path assets = std::filesystem::current_path(error) / "Assets";
    if(!error && std::filesystem::is_directory(assets, error)){
        return assets;
    }
    return std::filesystem::current_path(error);
}

bool sameAudioPipelineSettings(
    const AudioPipeline& left,
    const AudioPipeline& right
){
    return left.sampleRate == right.sampleRate &&
        left.maxVoices == right.maxVoices &&
        left.acoustics.quality == right.acoustics.quality &&
        left.acoustics.maxDistance == right.acoustics.maxDistance &&
        left.acoustics.hrtf == right.acoustics.hrtf &&
        left.doppler.enabled == right.doppler.enabled &&
        left.doppler.speedOfSound == right.doppler.speedOfSound &&
        left.doppler.metersPerUnit == right.doppler.metersPerUnit &&
        left.doppler.maxShift == right.doppler.maxShift;
}

QueueFamilyIndices findQueueFamilies(VkPhysicalDevice device, VkSurfaceKHR surface){
    QueueFamilyIndices indices;

    uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, nullptr);

    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, families.data());

    for(uint32_t index = 0; index < familyCount; ++index){
        const bool supportsGraphics = (families[index].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;

        VkBool32 supportsPresent = VK_FALSE;
        const VkResult result = vkGetPhysicalDeviceSurfaceSupportKHR(device, index, surface, &supportsPresent);
        const bool supportsPresentFamily = result == VK_SUCCESS && supportsPresent == VK_TRUE;

        if(supportsGraphics && supportsPresentFamily){
            indices.graphics = index;
            indices.present = index;
            break;
        }

        if(supportsGraphics && indices.graphics == std::numeric_limits<uint32_t>::max()){
            indices.graphics = index;
        }

        if(supportsPresentFamily && indices.present == std::numeric_limits<uint32_t>::max()){
            indices.present = index;
        }
    }

    return indices;
}

bool hasStencilComponent(VkFormat format){
    return format == VK_FORMAT_D32_SFLOAT_S8_UINT || format == VK_FORMAT_D24_UNORM_S8_UINT;
}

VkSurfaceFormatKHR chooseSurfaceFormat(const std::vector<VkSurfaceFormatKHR>& formats){
    for(const VkSurfaceFormatKHR& format : formats){
        if(format.format == VK_FORMAT_B8G8R8A8_SRGB && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR){
            return format;
        }
    }

    for(const VkSurfaceFormatKHR& format : formats){
        if(format.format == VK_FORMAT_R8G8B8A8_SRGB && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR){
            return format;
        }
    }

    return formats.front();
}

} // namespace

namespace engineg {

void setAssetRoot(const std::filesystem::path& root){
    globalAssetRoot() = root.lexically_normal();
}

std::filesystem::path assetRoot(){
    return globalAssetRoot();
}

} // namespace engineg

class Engine::Impl {
    public:
        Impl(
            BasicObject* root,
            const EngineProperties& properties,
            std::recursive_mutex* sceneMutex,
            BasicObject2D* root2D
        );
        ~Impl();

        void update();
        void update(double deltaSeconds);
        void pollEvents();
        void advance(double deltaSeconds);
        void setPaused(bool paused);
        bool isPaused() const;
        void setContentViewport(
            float x,
            float y,
            float width,
            float height
        );
        void setPipelineMappingGraph(const PipelineMappingGraph& graph){
            pipelineMappingGraph_ = graph;
        }
        void setAudioPipelineConfig(const AudioPipeline& pipeline);
        void setImageAssetRoot(const std::string& root){
            imageAssetRoot_ = root;
        }
        void render();
        bool shouldClose() const;
        bool isKeyDown(Engine::Key key) const;
        bool isKeyPressed(Engine::Key key) const;
        bool isMouseButtonDown(Engine::MouseButton button) const;
        bool isMouseButtonPressed(Engine::MouseButton button) const;
        const MouseState& mouseState() const;
        bool rayTracingAvailable() const;
        bool textureLimitWarning() const{
            return textureLimitWarning_;
        }
        const std::vector<const BasicObject*>& textureLimitObjects() const{
            return textureLimitObjects_;
        }
        bool physicalDeviceExtensionAvailable(const char* name) const;

        BasicObject* rootObject() const{
            return rootObject_;
        }

        BasicObject2D* root2D() const{
            return root2D_;
        }

        GLFWwindow* window() const{
            return window_;
        }

        EngineRenderContext renderContext() const;

        void setUiOverlay(std::function<void(VkCommandBuffer)> overlay){
            uiOverlay_ = std::move(overlay);
        }

        void reloadSceneAssets();

        void setSceneRoots(BasicObject* rootObject, BasicObject2D* root2D){
            rootObject_ = rootObject;
            root2D_ = root2D;
            ++audioEpoch_;
            AudioSceneSnapshot empty;
            empty.epoch = audioEpoch_;
            audioSystem_.updateScene(empty, 0.0);
        }

        void setPreviewCamera(BasicObject* camera, bool ignoreSceneCameras){
            previewCamera_ = camera;
            ignoreSceneCameras_ = ignoreSceneCameras;
        }

        AudioSystem& audioSystem(){
            return audioSystem_;
        }

        const AudioSystem& audioSystem() const{
            return audioSystem_;
        }

    private:
        struct GpuSubMesh {
            uint32_t firstIndex = 0;
            uint32_t indexCount = 0;
            uint32_t albedoIndex = 0;
            uint32_t normalIndex = 0;
            uint32_t ormIndex = 0;
            bool transparent = false;
            float metallic = 0.0f;
            float roughness = 0.5f;
            float normalScale = 1.0f;
            float alphaCutoff = 0.5f;
            float ior = 0.0f;
            glm::vec3 center = glm::vec3(0.0f);
            glm::vec4 baseColor = glm::vec4(1.0f);
            glm::vec3 reflectionColor = glm::vec3(0.04f);
        };

        struct GpuMesh {
            VkBuffer vertexBuffer = VK_NULL_HANDLE;
            VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
            VkBuffer indexBuffer = VK_NULL_HANDLE;
            VkDeviceMemory indexMemory = VK_NULL_HANDLE;
            std::vector<GpuSubMesh> subMeshes;

            // Skinning data (only present when the source mesh has a skeleton).
            bool skinned = false;
            VkBuffer rangeBuffer = VK_NULL_HANDLE;
            VkDeviceMemory rangeMemory = VK_NULL_HANDLE;
            VkBuffer influenceBuffer = VK_NULL_HANDLE;
            VkDeviceMemory influenceMemory = VK_NULL_HANDLE;
            uint32_t influenceCount = 0;
            std::vector<glm::mat4> restPalette;
        };

        struct GpuTexture {
            VkImage image = VK_NULL_HANDLE;
            VkDeviceMemory memory = VK_NULL_HANDLE;
            VkImageView view = VK_NULL_HANDLE;
        };

        struct GpuSkyboxResource {
            SkyboxMode mode = SkyboxMode::SolidColor;
            std::filesystem::path jsonPath;
            std::array<GpuTexture, 6> faces{};
            VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
            VkPipeline shaderPipeline = VK_NULL_HANDLE;
            VkPipeline shaderNoBlendPipeline = VK_NULL_HANDLE;
            VkPipeline shaderLayerPipeline = VK_NULL_HANDLE;
            glm::vec3 averageColor = glm::vec3(0.0f);
            bool valid = false;
        };

        struct RenderItem {
            BasicObject* object = nullptr;
            glm::mat4 model = glm::mat4(1.0f);
            glm::vec3 color = glm::vec3(1.0f);
            const GpuMesh* gpuMesh = nullptr;
            size_t shaderIndex = kInvalidShaderIndex;
            bool skinned = false;
            std::vector<glm::mat4> skinPalette;
            VkDescriptorSet skinSet = VK_NULL_HANDLE;
        };

        struct CameraView {
            Camera camera;
            glm::mat4 worldMatrix = glm::mat4(1.0f);
            glm::mat4 viewProjection = glm::mat4(1.0f);
            BasicObject* object = nullptr;
            bool hidden = false;
            glm::vec4 viewport = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
            double renderOrder = 0.0;
            // Integer pipes can feed the camera target size from a canvas
            // property (actualWidth/actualHeight). This aspect is the image
            // size the camera renders; the image is then stretched to the
            // target canvas rectangle.
            int targetWidth = 0;
            int targetHeight = 0;
            float sourceAspect = 0.0f;
            // Per-camera ray tracing pipeline and camera uniform slot.
            VkPipeline rayTracingPipeline = VK_NULL_HANDLE;
            uint32_t uniformIndex = 0;
        };

        struct CanvasView {
            BasicObject* camera = nullptr;
            BasicObject2D* canvasObject = nullptr;
            glm::vec4 rect = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
            double z = 0.0;
        };

        struct ImageGraphCameraTarget {
            uint32_t width = 0;
            uint32_t height = 0;
            VkImage image = VK_NULL_HANDLE;
            VkDeviceMemory imageMemory = VK_NULL_HANDLE;
            VkImageView imageView = VK_NULL_HANDLE;
            VkImage depthImage = VK_NULL_HANDLE;
            VkDeviceMemory depthMemory = VK_NULL_HANDLE;
            VkImageView depthView = VK_NULL_HANDLE;
            VkFramebuffer framebuffer = VK_NULL_HANDLE;
            VkImage skyboxImage = VK_NULL_HANDLE;
            VkDeviceMemory skyboxImageMemory = VK_NULL_HANDLE;
            VkImageView skyboxImageView = VK_NULL_HANDLE;
            VkFramebuffer skyboxFramebuffer = VK_NULL_HANDLE;
            VkDescriptorSet compositeSet = VK_NULL_HANDLE;
        };

        struct ImageGraphOutput {
            int nodeIndex = -1;
            int cameraIndex = -1;
            std::string port;
            uint32_t width = 0;
            uint32_t height = 0;
            VkImage image = VK_NULL_HANDLE;
            VkDeviceMemory imageMemory = VK_NULL_HANDLE;
            VkImageView imageView = VK_NULL_HANDLE;
            VkFramebuffer framebuffer = VK_NULL_HANDLE;
        };

        struct ImageGraphOperation {
            int nodeIndex = -1;
            VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
        };

        struct ImageGraphCanvasDraw {
            int canvasIndex = -1;
            int outputIndex = -1;
            VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
        };

        struct UiRect {
            glm::vec4 rect = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
            glm::vec4 color = glm::vec4(1.0f);
            // Texture coordinates at the top-left and bottom-right corners.
            glm::vec4 uv = glm::vec4(0.0f, 1.0f, 1.0f, 0.0f);
            VkDescriptorSet textureSet = VK_NULL_HANDLE;
            bool additive = false;
            double z = 0.0;
        };

        struct VideoTextureState {
            GpuTexture texture;
            VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
        };

        struct TextTextureState {
            GpuTexture texture;
            VkDescriptorSet descriptorSet = VK_NULL_HANDLE;
        };

        struct Particle3DBatch {
            uint32_t firstVertex = 0;
            uint32_t vertexCount = 0;
            VkDescriptorSet textureSet = VK_NULL_HANDLE;
            bool additive = false;
        };

        struct ParticleVertexBuffer {
            VkBuffer buffer = VK_NULL_HANDLE;
            VkDeviceMemory memory = VK_NULL_HANDLE;
            void* mapped = nullptr;
            VkDeviceSize capacity = 0;
        };

        struct LightView {
            Light light;
            glm::mat4 worldMatrix = glm::mat4(1.0f);
        };

        void initWindow(const EngineWindowProperties& windowProperties);
        void initVulkan();

        void startAudio();
        void restartAudio(bool preserveQualityOverride = true);
        void collectAudioSnapshot(double deltaSeconds);

        void createInstance();
        bool validationLayersAvailable() const;
        bool instanceExtensionAvailable(const char* name) const;
        void setupDebugMessenger();
        void createSurface();
        void pickPhysicalDevice();
        bool deviceSupportsSwapchain(VkPhysicalDevice device) const;
        void createLogicalDevice();

        void createSwapchain();
        void createImageViews();
        VkFormat findDepthFormat() const;
        VkFormat findSupportedFormat(
            const std::vector<VkFormat>& candidates,
            VkImageTiling tiling,
            VkFormatFeatureFlags features
        ) const;
        void createRenderPass();
        void createDescriptorSetLayout();
        void createShaderPipelines();
        VkShaderModule createShaderModule(const uint32_t* code, size_t size) const;

        void loadShaderConfigs();
        void resolveSceneShaders(BasicObject* object);
        size_t resolveShaderIndex(ShaderProp& shaderProp);
        VkPipeline resolveRayTracingPipeline(const std::string& configName);

        void createCommandPool();
        void createTextureSampler();
        void loadTextures(BasicObject* object);
        void loadTexturesRecursive(BasicObject* object);
        uint32_t loadTexture(const std::string& path, TextureRole role);
        // Registers an encoded image (PNG/BMP/...) already held in memory, keyed
        // by a stable string so self-contained models dedup against file paths.
        uint32_t loadTextureData(
            const uint8_t* data,
            size_t size,
            const std::string& key,
            TextureRole role
        );
        // Loads whichever texture a material slot refers to: embedded first,
        // then the file path used by imported models.
        uint32_t loadMaterialTexture(
            const Mesh& mesh,
            int textureIndex,
            const std::string& path,
            TextureRole role
        );
        // Cached index of a material texture slot; 0 is the 1x1 fallback.
        uint32_t resolveTextureIndex(
            const Mesh& mesh,
            int textureIndex,
            const std::string& path,
            TextureRole role
        ) const;
        uint32_t uploadTexturePixels(
            const uint8_t* pixels,
            int width,
            int height,
            const std::string& key,
            TextureRole role
        );
        GpuTexture createSampledTextureFromRgba(
            const uint8_t* pixels,
            int width,
            int height
        );
        VkDescriptorSet ensureTextTexture(
            const engineg::text::TextStyle& style,
            float pixelsPerUnit,
            float& logicalWidth,
            float& logicalHeight
        );
        void destroyGpuTexture(GpuTexture& texture);
        VkDescriptorSet createUiTextureDescriptor(
            VkImageView view,
            bool nearest
        );
        VkDescriptorSet uiTextureDescriptorForAlbedo(
            uint32_t textureIndex,
            bool nearest
        );
        uint32_t loadUiImageTexture(const std::string& source);
        VkDescriptorSet updateVideoTexture(VideoProp* video);
        void transitionImageLayout(
            VkImage image,
            VkFormat format,
            VkImageLayout oldLayout,
            VkImageLayout newLayout,
            uint32_t baseMipLevel = 0,
            uint32_t mipLevelCount = 1
        );
        void copyBufferToImage(
            VkBuffer buffer,
            VkImage image,
            const std::vector<VkBufferImageCopy>& regions
        );
        void destroyTextures(bool destroySampler = true);
        void destroyMeshCache();
        void updateTextureDescriptors();

        std::filesystem::path projectAssetRootPath() const;
        std::filesystem::path skyboxAssetRootPath() const;
        std::string skyboxResourceKey(
            SkyboxMode mode,
            const std::string& relativePath
        ) const;
        bool safeRelativeAssetPath(const std::string& value) const;
        bool resolveSkyboxJsonPath(
            SkyboxMode mode,
            const std::string& relativePath,
            std::filesystem::path& jsonPath,
            std::string& key
        ) const;
        GpuTexture createSkyboxTextureFromPixels(
            const uint8_t* pixels,
            int width,
            int height
        );
        GpuTexture createSkyboxRenderTargetTexture(
            uint32_t width,
            uint32_t height
        );
        void createSkyboxPipelines();
        void destroySkyboxPipelines();
        void destroySkyboxResources();
        VkPipeline createSkyboxGraphicsPipeline(
            VkRenderPass renderPass,
            VkPipelineLayout layout,
            const std::vector<uint32_t>& vertexCode,
            const std::vector<uint32_t>& fragmentCode,
            bool blend
        );
        GpuSkyboxResource* ensureSkyboxResource(
            SkyboxMode mode,
            const std::string& relativePath
        );
        const GpuSkyboxResource* findSkyboxResource(
            SkyboxMode mode,
            const std::string& relativePath
        ) const;
        void ensureCameraSkyboxResources(
            const std::vector<CameraView>& cameras
        );
        void drawSkyboxBackground(
            VkCommandBuffer commandBuffer,
            const CameraView& cameraView,
            const GpuSkyboxResource* resource,
            bool drawBase,
            bool blendLayer = true
        );
        void recordSkyboxEnvironmentBake(
            VkCommandBuffer commandBuffer,
            const CameraView& cameraView,
            const GpuSkyboxResource& resource
        );
        glm::vec3 computeShaderSkyboxAmbient(
            const CameraView& cameraView,
            const GpuSkyboxResource& resource
        );

        void createOitResources();
        void destroyOitResources();
        void createOitRenderPasses();
        void createOitPipelines();
        void createOitCompositeDescriptors();
        void createRayTracingResources();
        void destroyRayTracingResources();
        void buildRayTracingScene(const std::vector<RenderItem>& items);
        void createHardwareRayTracingResources();
        void destroyHardwareRayTracingResources();
        void updateRayTracingBlas(const std::vector<RtTriangle>& triangles);
        void recordAccelerationStructureBuilds(VkCommandBuffer commandBuffer);
        void writeRayTracingTlasDescriptor();
        void recordRayTracingCommandBuffer(
            VkCommandBuffer commandBuffer,
            uint32_t imageIndex,
            const std::vector<CameraView>& cameras,
            const std::vector<UiRect>& uiRects,
            bool previousColorIsPresent
        );
        void recordOitPass(
            VkCommandBuffer commandBuffer,
            const std::vector<RenderItem>& items,
            uint32_t cameraIndex,
            const glm::vec4& viewportRect
        );
        void recordOitComposite(
            VkCommandBuffer commandBuffer,
            uint32_t imageIndex,
            const std::vector<UiRect>& uiRects,
            bool drawOit = true,
            bool drawUi = true,
            bool clearColor = false
        );
        void createUiPipeline();
        void createParticle3DPipeline();
        void buildParticle3DBatches();
        void destroyParticle3DBuffers();
        void drawUiRects(VkCommandBuffer commandBuffer, const std::vector<UiRect>& uiRects);
        void createDepthResources();
        void createFramebuffers();
        void createFrameUniformBuffers();
        void createDescriptorPool();
        void createDescriptorSets();
        void createCommandBuffers();
        void createSyncObjects();
        void destroySyncObjects();
        void destroyFrameUniformBuffers();
        void ensureCameraUniformCapacity(uint32_t required);
        void ensureSkinCapacity(VkDeviceSize requiredPaletteBytes, uint32_t requiredSets);
        void prepareSkinFrame(
            std::vector<RenderItem>& items,
            const std::vector<VkDeviceSize>& paletteOffsets,
            const std::vector<size_t>& skinnedItems
        );
        void destroySkinResources();

        void recreateSwapchain();
        void cleanupSwapchain();
        void cleanup();

        void updateCameraUniforms(uint32_t frameIndex, const std::vector<CameraUniform>& uniforms);
        void updateLightUniform(uint32_t frameIndex, const std::vector<GpuLight>& lights);
        void recordCommandBuffer(
            VkCommandBuffer commandBuffer,
            uint32_t imageIndex,
            const std::vector<RenderItem>& items,
            const std::vector<CameraView>& cameras,
            const std::vector<UiRect>& uiRects,
            bool drawUi = true,
            const std::vector<CameraView>& backgroundCameras = {}
        );
        bool mappingGraphUsesImageTools() const;
        void createImageGraphPipelines();
        void destroyImageGraphPipelines();
        void destroyImageGraphPlanResources();
        bool ensureImageGraphResources(
            const std::vector<CameraView>& cameras,
            const std::vector<CanvasView>& canvases
        );
        void recordImageGraphCommandBuffer(
            VkCommandBuffer commandBuffer,
            uint32_t imageIndex,
            const std::vector<RenderItem>& items,
            const std::vector<CameraView>& cameras,
            const std::vector<CanvasView>& canvases,
            const std::vector<UiRect>& uiRects
        );
        void collectRenderItems(
            BasicObject* object,
            const glm::mat4& parentMatrix,
            std::vector<RenderItem>& items,
            std::vector<CameraView>& cameras,
            std::vector<LightView>& lights
        );
        void collectCanvases(
            BasicObject2D* object,
            std::vector<CanvasView>& canvases
        );
        void collectUiRects(
            BasicObject2D* object,
            std::vector<UiRect>& uiRects
        );
        void collectParticle3DQuads(
            BasicObject* object,
            const glm::mat4& parentMatrix,
            const std::vector<CameraView>& cameras,
            std::vector<UiRect>& uiRects
        );
        const GpuMesh& ensureMesh(BasicObject* object);

        uint32_t findMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags properties) const;
        void createBuffer(
            VkDeviceSize size,
            VkBufferUsageFlags usage,
            VkMemoryPropertyFlags properties,
            VkBuffer& buffer,
            VkDeviceMemory& memory
        ) const;
        void copyBuffer(VkBuffer source, VkBuffer destination, VkDeviceSize size) const;

        GLFWwindow* window_ = nullptr;
        std::function<void(VkCommandBuffer)> uiOverlay_;
        bool paused_ = false;
        EngineProperties properties_;
        AudioSystem audioSystem_;
        std::optional<AudioPipeline> authoredAudioPipeline_;
        std::optional<AudioPipeline> appliedAudioPipeline_;
        bool audioInitialized_ = false;
        bool audioWarningLogged_ = false;
        bool warnedMultipleRecorders_ = false;
        std::uint64_t audioEpoch_ = 1;
        glm::vec4 contentViewport_ = glm::vec4(0.0f, 0.0f, 1.0f, 1.0f);
        PipelineMappingGraph pipelineMappingGraph_;
        std::string imageAssetRoot_;
        BasicObject* rootObject_ = nullptr;
        BasicObject2D* root2D_ = nullptr;
        BasicObject* previewCamera_ = nullptr;
        bool ignoreSceneCameras_ = false;
        bool glfwInitialized_ = false;
        bool validationEnabled_ = false;
        bool warnedNoCamera_ = false;
        bool warnedTooManyLights_ = false;

        VkInstance instance_ = VK_NULL_HANDLE;
        VkDebugUtilsMessengerEXT debugMessenger_ = VK_NULL_HANDLE;
        VkSurfaceKHR surface_ = VK_NULL_HANDLE;
        VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
        VkDevice device_ = VK_NULL_HANDLE;
        uint32_t graphicsFamily_ = 0;
        VkQueue graphicsQueue_ = VK_NULL_HANDLE;

        VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
        std::vector<VkImage> swapchainImages_;
        std::vector<VkImageView> swapchainImageViews_;
        VkFormat swapchainFormat_ = VK_FORMAT_UNDEFINED;
        VkExtent2D swapchainExtent_ = {0, 0};

        VkFormat depthFormat_ = VK_FORMAT_UNDEFINED;
        VkImage depthImage_ = VK_NULL_HANDLE;
        VkDeviceMemory depthImageMemory_ = VK_NULL_HANDLE;
        VkImageView depthImageView_ = VK_NULL_HANDLE;
        std::vector<VkFramebuffer> framebuffers_;

        VkRenderPass renderPass_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout descriptorSetLayout_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout skinDescriptorSetLayout_ = VK_NULL_HANDLE;
        VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
        VkPipelineLayout skinnedPipelineLayout_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout skyboxCubemapSetLayout_ = VK_NULL_HANDLE;
        VkDescriptorPool skyboxDescriptorPool_ = VK_NULL_HANDLE;
        VkPipelineLayout skyboxNoImageLayout_ = VK_NULL_HANDLE;
        VkPipelineLayout skyboxCubemapLayout_ = VK_NULL_HANDLE;
        VkPipeline skyboxSolidPipeline_ = VK_NULL_HANDLE;
        VkPipeline skyboxCubemapPipeline_ = VK_NULL_HANDLE;
        VkPipeline skyboxCubemapNoBlendPipeline_ = VK_NULL_HANDLE;
        VkPipeline skyboxCubemapLayerPipeline_ = VK_NULL_HANDLE;
        VkDescriptorSet skyboxFallbackEnvSet_ = VK_NULL_HANDLE;
        std::array<GpuTexture, 6> skyboxEnvBakeFaces_{};
        std::array<VkFramebuffer, 6> skyboxEnvBakeFramebuffers_{};
        VkDescriptorSet skyboxBakedEnvSet_ = VK_NULL_HANDLE;
        GpuTexture skyboxFallbackTexture_{};
        std::unordered_map<std::string, GpuSkyboxResource> skyboxResources_;
        std::unordered_set<std::string> warnedSkyboxes_;
        std::vector<VkPipeline> shaderPipelines_;
        std::vector<VkPipeline> transparentShaderPipelines_;
        std::vector<VkPipeline> transparentBackShaderPipelines_;
        std::vector<VkPipeline> skinnedShaderPipelines_;
        std::vector<VkPipeline> skinnedTransparentShaderPipelines_;
        std::vector<VkPipeline> skinnedTransparentBackShaderPipelines_;
        std::unordered_set<size_t> warnedUnskinnedShaders_;

        std::vector<ShaderConfig> shaders_;
        std::unordered_map<std::string, size_t> shaderIndexByFile_;
        std::unordered_set<std::string> warnedShaderFiles_;
        std::unordered_set<std::string> warnedRayTracingShaderFiles_;

        VkCommandPool commandPool_ = VK_NULL_HANDLE;
        std::vector<VkCommandBuffer> commandBuffers_;
        std::vector<VkCommandBuffer> rtCommandBuffers_;

        std::vector<VkBuffer> cameraUniformBuffers_;
        std::vector<VkDeviceMemory> cameraUniformMemories_;
        std::vector<void*> cameraUniformMapped_;
        VkDeviceSize cameraUniformStride_ = 0;
        uint32_t cameraUniformCapacity_ = 0;

        std::vector<VkBuffer> lightBuffers_;
        std::vector<VkDeviceMemory> lightMemories_;
        std::vector<void*> lightMapped_;

        // Per-frame skinning palettes and ephemeral skin descriptor sets.
        std::vector<VkBuffer> skinPaletteBuffers_;
        std::vector<VkDeviceMemory> skinPaletteMemories_;
        std::vector<void*> skinPaletteMapped_;
        VkDeviceSize skinPaletteCapacity_ = 0;
        VkDeviceSize skinPaletteAlignment_ = 1;
        VkDeviceSize maxStorageBufferRange_ = 0;
        uint32_t maxImageDimension2D_ = 16384;
        std::vector<VkDescriptorPool> skinDescriptorPools_;
        uint32_t skinDescriptorCapacity_ = 0;

        VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
        std::vector<VkDescriptorSet> descriptorSets_;

        std::vector<VkSemaphore> imageAvailableSemaphores_;
        std::vector<VkSemaphore> renderFinishedSemaphores_;
        std::vector<VkFence> inFlightFences_;
        uint32_t currentFrame_ = 0;

        // GPU buffers are uploaded lazily on first use.
        std::unordered_map<BasicObject*, GpuMesh> meshes_;

        std::vector<GpuTexture> albedoTextures_;
        std::vector<GpuTexture> normalTextures_;
        std::vector<GpuTexture> ormTextures_;
        std::unordered_map<std::string, uint32_t> albedoTextureIndices_;
        std::unordered_map<std::string, uint32_t> svgTextureIndices_;
        std::unordered_map<std::string, uint32_t> normalTextureIndices_;
        std::unordered_map<std::string, uint32_t> ormTextureIndices_;
        VkSampler textureSampler_ = VK_NULL_HANDLE;
        VkSampler nearestTextureSampler_ = VK_NULL_HANDLE;

        VkRenderPass oitRenderPass_ = VK_NULL_HANDLE;
        VkRenderPass oitCompositeRenderPass_ = VK_NULL_HANDLE;
        VkFramebuffer oitFramebuffer_ = VK_NULL_HANDLE;
        VkImage oitAccumImage_ = VK_NULL_HANDLE;
        VkDeviceMemory oitAccumMemory_ = VK_NULL_HANDLE;
        VkImageView oitAccumView_ = VK_NULL_HANDLE;
        VkImage oitRevealImage_ = VK_NULL_HANDLE;
        VkDeviceMemory oitRevealMemory_ = VK_NULL_HANDLE;
        VkImageView oitRevealView_ = VK_NULL_HANDLE;
        VkPipeline oitPipeline_ = VK_NULL_HANDLE;
        VkPipeline oitSkinPipeline_ = VK_NULL_HANDLE;
        VkPipeline oitCompositePipeline_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout oitCompositeSetLayout_ = VK_NULL_HANDLE;
        VkDescriptorPool oitCompositePool_ = VK_NULL_HANDLE;
        VkDescriptorSet oitCompositeSet_ = VK_NULL_HANDLE;
        VkPipelineLayout oitCompositePipelineLayout_ = VK_NULL_HANDLE;

        VkRenderPass imageToolRenderPass_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout imageOpDescriptorSetLayout_ = VK_NULL_HANDLE;
        VkPipelineLayout imageOpPipelineLayout_ = VK_NULL_HANDLE;
        VkPipeline imageToolPipeline_ = VK_NULL_HANDLE;
        VkPipeline canvasDisplayPipeline_ = VK_NULL_HANDLE;
        VkPipeline imageGraphCompositePipeline_ = VK_NULL_HANDLE;
        std::vector<ImageGraphCameraTarget> imageGraphCameraTargets_;
        std::vector<ImageGraphOutput> imageGraphOutputs_;
        std::vector<ImageGraphOperation> imageGraphOperations_;
        std::vector<ImageGraphCanvasDraw> imageGraphCanvasDraws_;
        VkDescriptorPool imageGraphDescriptorPool_ = VK_NULL_HANDLE;
        std::string imageGraphSignature_;
        bool imageGraphPlanReady_ = false;

        VkImage rtImage_ = VK_NULL_HANDLE;
        VkDeviceMemory rtImageMemory_ = VK_NULL_HANDLE;
        VkImageView rtImageView_ = VK_NULL_HANDLE;
        VkExtent2D rtExtent_{};
        std::vector<VkPipeline> rtShaderPipelines_;
        VkBuffer rtTriangleBuffer_ = VK_NULL_HANDLE;
        VkDeviceMemory rtTriangleMemory_ = VK_NULL_HANDLE;
        void* rtTriangleMapped_ = nullptr;
        VkDeviceSize rtTriangleBufferSize_ = 0;
        VkBuffer rtMaterialBuffer_ = VK_NULL_HANDLE;
        VkDeviceMemory rtMaterialMemory_ = VK_NULL_HANDLE;
        void* rtMaterialMapped_ = nullptr;
        VkDeviceSize rtMaterialBufferSize_ = 0;
        VkDescriptorSetLayout rtSceneSetLayout_ = VK_NULL_HANDLE;
        VkDescriptorPool rtScenePool_ = VK_NULL_HANDLE;
        VkDescriptorSet rtSceneSet_ = VK_NULL_HANDLE;
        VkPipelineLayout rtPipelineLayout_ = VK_NULL_HANDLE;
        VkPipeline rtPipeline_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout rtCompositeSetLayout_ = VK_NULL_HANDLE;
        VkDescriptorPool rtCompositePool_ = VK_NULL_HANDLE;
        VkDescriptorSet rtCompositeSet_ = VK_NULL_HANDLE;
        VkPipelineLayout rtCompositePipelineLayout_ = VK_NULL_HANDLE;
        VkPipeline rtCompositePipeline_ = VK_NULL_HANDLE;
        VkPipeline uiPipeline_ = VK_NULL_HANDLE;
        VkPipeline uiAdditivePipeline_ = VK_NULL_HANDLE;
        VkPipelineLayout uiPipelineLayout_ = VK_NULL_HANDLE;
        VkPipeline particle3DPipeline_ = VK_NULL_HANDLE;
        VkPipeline particle3DAdditivePipeline_ = VK_NULL_HANDLE;
        VkPipelineLayout particle3DPipelineLayout_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout uiTextureSetLayout_ = VK_NULL_HANDLE;
        VkDescriptorPool uiTexturePool_ = VK_NULL_HANDLE;
        VkDescriptorSet uiWhiteTextureSet_ = VK_NULL_HANDLE;
        std::unordered_map<std::uint64_t, VkDescriptorSet> uiTextureSets_;
        std::unordered_map<std::uint64_t, VkImageView> uiTextureViews_;
        std::unordered_map<VideoProp*, VideoTextureState> videoTextures_;
        std::unordered_map<std::string, TextTextureState> textTextureCache_;
        std::vector<Particle3DBatch> particle3DBatches_;
        ParticleVertexBuffer particleVertexBuffers_[kFramesInFlight]{};
        int rtTriangleCount_ = 0;
        int rtMaterialCount_ = 0;
        uint32_t rtFrameIndex_ = 0;

        bool hardwareRayTracingAvailable_ = false;
        uint32_t instanceApiVersion_ = VK_API_VERSION_1_0;
        uint32_t rtScratchAlignment_ = 256;
        VkPipeline rtHardwarePipeline_ = VK_NULL_HANDLE;

        PFN_vkGetBufferDeviceAddress getBufferDeviceAddress_ = nullptr;
        PFN_vkCreateAccelerationStructureKHR createAccelerationStructure_ = nullptr;
        PFN_vkDestroyAccelerationStructureKHR destroyAccelerationStructure_ = nullptr;
        PFN_vkGetAccelerationStructureBuildSizesKHR getAccelerationStructureBuildSizes_ = nullptr;
        PFN_vkCmdBuildAccelerationStructuresKHR cmdBuildAccelerationStructures_ = nullptr;
        PFN_vkGetAccelerationStructureDeviceAddressKHR getAccelerationStructureDeviceAddress_ = nullptr;

        VkBuffer rtAsVertexBuffer_ = VK_NULL_HANDLE;
        VkDeviceMemory rtAsVertexMemory_ = VK_NULL_HANDLE;
        void* rtAsVertexMapped_ = nullptr;
        VkDeviceSize rtAsVertexBufferSize_ = 0;
        VkDeviceAddress rtAsVertexAddress_ = 0;
        uint32_t rtBlasTriangleCapacity_ = 0;

        VkBuffer rtAsInstanceBuffer_ = VK_NULL_HANDLE;
        VkDeviceMemory rtAsInstanceMemory_ = VK_NULL_HANDLE;
        void* rtAsInstanceMapped_ = nullptr;
        VkDeviceAddress rtAsInstanceAddress_ = 0;

        VkAccelerationStructureKHR rtBlas_ = VK_NULL_HANDLE;
        VkBuffer rtBlasBuffer_ = VK_NULL_HANDLE;
        VkDeviceMemory rtBlasMemory_ = VK_NULL_HANDLE;
        VkDeviceAddress rtBlasAddress_ = 0;
        VkBuffer rtBlasScratchBuffer_ = VK_NULL_HANDLE;
        VkDeviceMemory rtBlasScratchMemory_ = VK_NULL_HANDLE;
        VkDeviceAddress rtBlasScratchAddress_ = 0;
        VkDeviceSize rtBlasScratchSize_ = 0;

        VkAccelerationStructureKHR rtTlas_ = VK_NULL_HANDLE;
        VkBuffer rtTlasBuffer_ = VK_NULL_HANDLE;
        VkDeviceMemory rtTlasMemory_ = VK_NULL_HANDLE;
        VkBuffer rtTlasScratchBuffer_ = VK_NULL_HANDLE;
        VkDeviceMemory rtTlasScratchMemory_ = VK_NULL_HANDLE;
        VkDeviceAddress rtTlasScratchAddress_ = 0;
        VkDeviceSize rtTlasScratchSize_ = 0;

        std::recursive_mutex* sceneMutex_ = nullptr;
        AnimationRuntime animationRuntime_;
        bool rayTracingAvailable_ = false;
        bool warnedRayTracingUnavailable_ = false;
        bool textureLimitWarning_ = false;
        const BasicObject* currentTextureObject_ = nullptr;
        std::vector<const BasicObject*> textureLimitObjects_;

        std::array<unsigned char, GLFW_KEY_LAST + 1> keysDown_{};
        std::array<unsigned char, GLFW_KEY_LAST + 1> keysPressed_{};
        std::array<unsigned char, GLFW_MOUSE_BUTTON_LAST + 1> mouseButtonsDown_{};
        std::array<unsigned char, GLFW_MOUSE_BUTTON_LAST + 1> mouseButtonsPressed_{};
        MouseState mouseState_{};
        double lastMouseX_ = 0.0;
        double lastMouseY_ = 0.0;
        bool firstMouse_ = true;

        std::chrono::steady_clock::time_point lastUpdateTime_{};
        bool hasUpdateTime_ = false;

        static void keyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
        static void mouseButtonCallback(GLFWwindow* window, int button, int action, int mods);
        static void cursorPositionCallback(GLFWwindow* window, double x, double y);
        static void scrollCallback(GLFWwindow* window, double xOffset, double yOffset);
        void clearTransientInput();
};

void initBehaviorsRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }

    object->initBehaviors();

    for(BasicObject* child : object->const_children){
        initBehaviorsRecursive(child);
    }

    for(BasicObject* child : object->dynamic_children){
        initBehaviorsRecursive(child);
    }
}

void attachBehaviorsRecursive(BasicObject* object, Engine& engine){
    if(object == nullptr){
        return;
    }

    object->attachEngine(engine);

    for(BasicObject* child : object->const_children){
        attachBehaviorsRecursive(child, engine);
    }

    for(BasicObject* child : object->dynamic_children){
        attachBehaviorsRecursive(child, engine);
    }
}

void detachBehaviorsRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }

    object->detachEngine();

    for(BasicObject* child : object->const_children){
        detachBehaviorsRecursive(child);
    }

    for(BasicObject* child : object->dynamic_children){
        detachBehaviorsRecursive(child);
    }
}

void startBehaviorsRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }

    object->startBehaviors();

    for(BasicObject* child : object->const_children){
        startBehaviorsRecursive(child);
    }

    for(BasicObject* child : object->dynamic_children){
        startBehaviorsRecursive(child);
    }
}

void destroyBehaviorsRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }

    object->destroyBehaviors();

    for(BasicObject* child : object->const_children){
        destroyBehaviorsRecursive(child);
    }

    for(BasicObject* child : object->dynamic_children){
        destroyBehaviorsRecursive(child);
    }
}

void updateObjectsRecursive(BasicObject* object, double deltaSeconds, AnimationRuntime& animationRuntime){
    if(object == nullptr || object->hidden){
        return;
    }

    object->onUpdate(deltaSeconds);
    animationRuntime.stepObject(object, deltaSeconds);
    if(ParticleSystemProp* particles = dynamic_cast<ParticleSystemProp*>(object)){
        Vec3 position{0.0, 0.0, 0.0};
        Vec4 rotation{0.0, 0.0, 0.0, 1.0};
        Vec3 scale{1.0, 1.0, 1.0};
        if(TransformProp* transform = dynamic_cast<TransformProp*>(object)){
            position = transform->transform.translate;
            rotation = transform->transform.rotate;
            scale = transform->transform.scale;
        }
        particles->step(deltaSeconds, position, rotation, scale);
    }

    for(BasicObject* child : object->const_children){
        updateObjectsRecursive(child, deltaSeconds, animationRuntime);
    }

    for(BasicObject* child : object->dynamic_children){
        updateObjectsRecursive(child, deltaSeconds, animationRuntime);
    }

    object->onReversedUpdate(deltaSeconds);
}

void renderObjectsRecursive(BasicObject* object){
    if(object == nullptr || object->hidden){
        return;
    }

    object->onRender();

    for(BasicObject* child : object->const_children){
        renderObjectsRecursive(child);
    }

    for(BasicObject* child : object->dynamic_children){
        renderObjectsRecursive(child);
    }

    object->onReversedRender();
}

void init2DRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }

    object->initBehaviors();

    for(BasicObject2D* child : object->const_children){
        init2DRecursive(child);
    }

    for(BasicObject2D* child : object->dynamic_children){
        init2DRecursive(child);
    }
}

void attach2DRecursive(BasicObject2D* object, Engine& engine){
    if(object == nullptr){
        return;
    }

    object->attachEngine(engine);

    for(BasicObject2D* child : object->const_children){
        attach2DRecursive(child, engine);
    }

    for(BasicObject2D* child : object->dynamic_children){
        attach2DRecursive(child, engine);
    }
}

void detach2DRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }

    object->detachEngine();

    for(BasicObject2D* child : object->const_children){
        detach2DRecursive(child);
    }

    for(BasicObject2D* child : object->dynamic_children){
        detach2DRecursive(child);
    }
}

void start2DRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }

    object->startBehaviors();

    for(BasicObject2D* child : object->const_children){
        start2DRecursive(child);
    }

    for(BasicObject2D* child : object->dynamic_children){
        start2DRecursive(child);
    }
}

void destroy2DRecursive(BasicObject2D* object){
    if(object == nullptr){
        return;
    }

    object->destroyBehaviors();

    for(BasicObject2D* child : object->const_children){
        destroy2DRecursive(child);
    }

    for(BasicObject2D* child : object->dynamic_children){
        destroy2DRecursive(child);
    }
}

void update2DRecursive(
    BasicObject2D* object,
    double deltaSeconds,
    const std::string& videoDirectory
){
    if(object == nullptr || object->hidden){
        return;
    }

    object->onUpdate(deltaSeconds);
    if(VideoProp* video = dynamic_cast<VideoProp*>(object)){
        video->update(deltaSeconds, videoDirectory);
    }
    if(ParticleSystem2DProp* particles = dynamic_cast<ParticleSystem2DProp*>(object)){
        Vec3 position{0.0, 0.0, 0.0};
        if(Transform2DProp* transform = dynamic_cast<Transform2DProp*>(object)){
            position = transform->transform2D.position;
        }
        particles->step(deltaSeconds, position);
    }

    for(BasicObject2D* child : object->const_children){
        update2DRecursive(child, deltaSeconds, videoDirectory);
    }

    for(BasicObject2D* child : object->dynamic_children){
        update2DRecursive(child, deltaSeconds, videoDirectory);
    }

    object->onReversedUpdate(deltaSeconds);
}

void render2DRecursive(BasicObject2D* object){
    if(object == nullptr || object->hidden){
        return;
    }

    object->onRender();

    for(BasicObject2D* child : object->const_children){
        render2DRecursive(child);
    }

    for(BasicObject2D* child : object->dynamic_children){
        render2DRecursive(child);
    }

    object->onReversedRender();
}

void addPipe(std::vector<Pipe*>& pipes, Pipe* pipe){
    if(pipe == nullptr){
        return;
    }

    if(std::find(pipes.begin(), pipes.end(), pipe) == pipes.end()){
        pipes.push_back(pipe);
    }
}

void collectPipesRecursive(BasicObject* object, std::vector<Pipe*>& pipes){
    if(object == nullptr || object->hidden){
        return;
    }

    if(GraphicPipeInputProp* pipeProp = dynamic_cast<GraphicPipeInputProp*>(object)){
        addPipe(pipes, pipeProp->pipe);
    }

    for(BasicObject* child : object->const_children){
        collectPipesRecursive(child, pipes);
    }

    for(BasicObject* child : object->dynamic_children){
        collectPipesRecursive(child, pipes);
    }
}

void collectPipes2DRecursive(BasicObject2D* object, std::vector<Pipe*>& pipes){
    if(object == nullptr || object->hidden){
        return;
    }

    if(CanvasProp* canvasProp = dynamic_cast<CanvasProp*>(object)){
        addPipe(pipes, canvasProp->canvas.pipe);
    }

    for(BasicObject2D* child : object->const_children){
        collectPipes2DRecursive(child, pipes);
    }

    for(BasicObject2D* child : object->dynamic_children){
        collectPipes2DRecursive(child, pipes);
    }
}

void Engine::initialize(
    BasicObject* rootObject,
    BasicObject2D* root2D,
    const EngineProperties& properties
){
    if(rootObject == nullptr){
        throw std::invalid_argument("Engine: rootObject must not be null");
    }

    if(properties.graphics.window.width <= 0 || properties.graphics.window.height <= 0){
        throw std::invalid_argument("Engine: window size must be positive");
    }

    properties_ = properties;

    try{
        attachBehaviorsRecursive(rootObject, *this);
        initBehaviorsRecursive(rootObject);
        if(root2D != nullptr){
            attach2DRecursive(root2D, *this);
            init2DRecursive(root2D);
        }
        collectPipesRecursive(rootObject, pipes);
        collectPipes2DRecursive(root2D, pipes);

        impl = new Impl(
            rootObject,
            properties_,
            &sceneMutex_,
            root2D
        );

        startBehaviorsRecursive(rootObject);
        if(root2D != nullptr){
            start2DRecursive(root2D);
        }
    }catch(...){
        try{
            destroy2DRecursive(root2D);
            detach2DRecursive(root2D);
            destroyBehaviorsRecursive(rootObject);
            detachBehaviorsRecursive(rootObject);
        }catch(...){
        }

        delete impl;
        impl = nullptr;
        throw;
    }
}

Engine::Engine(BasicObject* rootObject, int width, int height, const std::string& title){
    EngineProperties properties;
    properties.graphics.window.width = width;
    properties.graphics.window.height = height;
    properties.graphics.window.title = title;
    initialize(rootObject, nullptr, properties);
}

Engine::Engine(
    BasicObject* rootObject,
    BasicObject2D* root2D,
    int width,
    int height,
    const std::string& title
){
    EngineProperties properties;
    properties.graphics.window.width = width;
    properties.graphics.window.height = height;
    properties.graphics.window.title = title;
    initialize(rootObject, root2D, properties);
}

Engine::Engine(
    BasicObject* rootObject,
    BasicObject2D* root2D,
    const EngineProperties& properties
){
    initialize(rootObject, root2D, properties);
}

Engine::Engine(BasicObject* rootObject, const EngineProperties& properties){
    initialize(rootObject, nullptr, properties);
}

Engine::~Engine(){
    if(impl != nullptr){
        BasicObject* root = impl->rootObject();

        try{
            destroyBehaviorsRecursive(root);
        }catch(const std::exception& exception){
            std::fprintf(stderr, "[engine] behavior onDestroy failed: %s\n", exception.what());
        }catch(...){
            std::fprintf(stderr, "[engine] behavior onDestroy failed\n");
        }

        detachBehaviorsRecursive(root);

        BasicObject2D* root2D = impl->root2D();

        try{
            destroy2DRecursive(root2D);
        }catch(const std::exception& exception){
            std::fprintf(stderr, "[engine] 2D behavior onDestroy failed: %s\n", exception.what());
        }catch(...){
            std::fprintf(stderr, "[engine] 2D behavior onDestroy failed\n");
        }

        detach2DRecursive(root2D);
        delete impl;
        impl = nullptr;
    }
}

void Engine::update(){
    std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
    impl->update();
}

void Engine::update(double deltaSeconds){
    std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
    impl->update(deltaSeconds);
}

void Engine::pollEvents(){
    std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
    impl->pollEvents();
}

void Engine::advance(double deltaSeconds){
    std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
    impl->advance(deltaSeconds);
}

void Engine::setPaused(bool paused){
    if(impl != nullptr){
        impl->setPaused(paused);
    }
}

bool Engine::isPaused() const{
    return impl != nullptr && impl->isPaused();
}

void Engine::render(){
    impl->render();
}

bool Engine::shouldClose() const{
    return impl == nullptr || impl->shouldClose();
}

BasicObject* Engine::rootObject() const{
    return impl != nullptr ? impl->rootObject() : nullptr;
}

BasicObject2D* Engine::root2D() const{
    return impl != nullptr ? impl->root2D() : nullptr;
}

const EngineProperties& Engine::properties() const{
    return properties_;
}

const EngineGraphicsProperties& Engine::graphics() const{
    return properties_.graphics;
}

AudioControl& Engine::audio(){
    return impl->audioSystem();
}

const AudioControl& Engine::audio() const{
    return impl->audioSystem();
}

GLFWwindow* Engine::window() const{
    return impl != nullptr ? impl->window() : nullptr;
}

EngineRenderContext Engine::renderContext() const{
    return impl != nullptr ? impl->renderContext() : EngineRenderContext{};
}

void Engine::setUiOverlay(UiOverlay overlay){
    if(impl != nullptr){
        impl->setUiOverlay(std::move(overlay));
    }
}

void Engine::reloadSceneAssets(){
    if(impl != nullptr){
        std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
        impl->reloadSceneAssets();
    }
}

void Engine::setSceneRoots(BasicObject* root3D, BasicObject2D* root2D){
    if(impl != nullptr){
        std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
        impl->setSceneRoots(root3D, root2D);
        pipes.clear();
        collectPipesRecursive(root3D, pipes);
        collectPipes2DRecursive(root2D, pipes);
    }
}

void Engine::setPreviewCamera(BasicObject* camera, bool ignoreSceneCameras){
    if(impl != nullptr){
        std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
        impl->setPreviewCamera(camera, ignoreSceneCameras);
    }
}

void Engine::setContentViewport(
    float x,
    float y,
    float width,
    float height
){
    if(impl != nullptr){
        std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
        impl->setContentViewport(x, y, width, height);
    }
}

void Engine::setPipelineMappingGraph(const PipelineMappingGraph& graph){
    if(impl != nullptr){
        std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
        impl->setPipelineMappingGraph(graph);
    }
}

void Engine::setAudioGraph(const AudioGraph& graph){
    if(impl != nullptr){
        std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
        impl->audioSystem().setAudioGraph(graph);
    }
}

void Engine::setAudioPipeline(const AudioPipeline& pipeline){
    if(impl != nullptr){
        std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
        impl->setAudioPipelineConfig(pipeline);
    }
}

void Engine::setImageAssetRoot(const std::string& root){
    if(impl != nullptr){
        std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
        impl->setImageAssetRoot(root);
    }
}

bool Engine::rayTracingAvailable() const{
    return impl != nullptr && impl->rayTracingAvailable();
}

bool Engine::hasTextureLimitWarning() const{
    return impl != nullptr && impl->textureLimitWarning();
}

const std::vector<const BasicObject*>& Engine::textureLimitObjects() const{
    static const std::vector<const BasicObject*> empty;
    return impl != nullptr ? impl->textureLimitObjects() : empty;
}

bool Engine::isKeyDown(Key key) const{
    return impl != nullptr && impl->isKeyDown(key);
}

bool Engine::isKeyPressed(Key key) const{
    return impl != nullptr && impl->isKeyPressed(key);
}

bool Engine::isMouseButtonDown(MouseButton button) const{
    return impl != nullptr && impl->isMouseButtonDown(button);
}

bool Engine::isMouseButtonPressed(MouseButton button) const{
    return impl != nullptr && impl->isMouseButtonPressed(button);
}

const MouseState& Engine::mouseState() const{
    static const MouseState emptyState{};
    return impl != nullptr ? impl->mouseState() : emptyState;
}

Engine::Impl::Impl(
    BasicObject* root,
    const EngineProperties& properties,
    std::recursive_mutex* sceneMutex,
    BasicObject2D* root2D
) : properties_(properties),
    rootObject_(root),
    root2D_(root2D),
    sceneMutex_(sceneMutex){
    try{
        initWindow(properties_.graphics.window);
        initVulkan();
        startAudio();
    }catch(...){
        cleanup();
        throw;
    }
}

Engine::Impl::~Impl(){
    audioSystem_.stop();
    cleanup();
}

bool Engine::Impl::shouldClose() const{
    return window_ == nullptr || glfwWindowShouldClose(window_);
}

void Engine::Impl::clearTransientInput(){
    keysPressed_.fill(0);
    mouseButtonsPressed_.fill(0);
    mouseState_.deltaX = 0.0;
    mouseState_.deltaY = 0.0;
    mouseState_.scrollX = 0.0;
    mouseState_.scrollY = 0.0;
}

void Engine::Impl::update(){
    const auto now = std::chrono::steady_clock::now();
    double deltaSeconds = 0.0;

    if(hasUpdateTime_){
        deltaSeconds = std::chrono::duration<double>(now - lastUpdateTime_).count();
    }

    lastUpdateTime_ = now;
    hasUpdateTime_ = true;
    update(deltaSeconds);
}

void Engine::Impl::update(double deltaSeconds){
    clearTransientInput();
    glfwPollEvents();
    advance(deltaSeconds);
}

void Engine::Impl::pollEvents(){
    glfwPollEvents();
}

void Engine::Impl::advance(double deltaSeconds){
    deltaSeconds = std::clamp(deltaSeconds, 0.0, 1.0);

    if(paused_){
        return;
    }

    updateObjectsRecursive(rootObject_, deltaSeconds, animationRuntime_);
    update2DRecursive(
        root2D_,
        deltaSeconds,
        (projectAssetRootPath() / "Assets" / "Videos").u8string()
    );
    collectAudioSnapshot(deltaSeconds);
    clearTransientInput();
}

void Engine::Impl::setPaused(bool paused){
    paused_ = paused;
    audioSystem_.setPaused(paused);
}

bool Engine::Impl::isPaused() const{
    return paused_;
}

void Engine::Impl::setContentViewport(
    float x,
    float y,
    float width,
    float height
){
    contentViewport_ = glm::vec4(x, y, width, height);
}

EngineRenderContext Engine::Impl::renderContext() const{
    EngineRenderContext context{};
    context.window = window_;
    context.instance = instance_;
    context.physicalDevice = physicalDevice_;
    context.device = device_;
    context.graphicsQueue = graphicsQueue_;
    context.graphicsFamily = graphicsFamily_;
    context.uiRenderPass = oitCompositeRenderPass_;
    context.swapchainFormat = swapchainFormat_;
    context.swapchainExtent = swapchainExtent_;
    context.swapchainImageCount = static_cast<uint32_t>(swapchainImages_.size());
    return context;
}

void Engine::Impl::keyCallback(
    GLFWwindow* window,
    int key,
    int scancode,
    int action,
    int mods
){
    (void)scancode;
    (void)mods;

    Impl* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));

    if(impl == nullptr || key < 0 || key > GLFW_KEY_LAST){
        return;
    }

    if(action == GLFW_PRESS){
        if(impl->keysDown_[key] == 0){
            impl->keysPressed_[key] = 1;
        }
        impl->keysDown_[key] = 1;
    }else if(action == GLFW_RELEASE){
        impl->keysDown_[key] = 0;
    }
}

void Engine::Impl::mouseButtonCallback(
    GLFWwindow* window,
    int button,
    int action,
    int mods
){
    (void)mods;

    Impl* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));

    if(impl == nullptr || button < 0 || button > GLFW_MOUSE_BUTTON_LAST){
        return;
    }

    if(action == GLFW_PRESS){
        if(impl->mouseButtonsDown_[button] == 0){
            impl->mouseButtonsPressed_[button] = 1;
        }
        impl->mouseButtonsDown_[button] = 1;
    }else if(action == GLFW_RELEASE){
        impl->mouseButtonsDown_[button] = 0;
    }
}

void Engine::Impl::cursorPositionCallback(GLFWwindow* window, double x, double y){
    Impl* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));

    if(impl == nullptr){
        return;
    }

    if(impl->firstMouse_){
        impl->firstMouse_ = false;
    }else{
        impl->mouseState_.deltaX += x - impl->lastMouseX_;
        impl->mouseState_.deltaY += y - impl->lastMouseY_;
    }

    impl->lastMouseX_ = x;
    impl->lastMouseY_ = y;
    impl->mouseState_.x = x;
    impl->mouseState_.y = y;
}

void Engine::Impl::scrollCallback(GLFWwindow* window, double xOffset, double yOffset){
    Impl* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));

    if(impl == nullptr){
        return;
    }

    impl->mouseState_.scrollX += xOffset;
    impl->mouseState_.scrollY += yOffset;
}

bool Engine::Impl::isKeyDown(Engine::Key key) const{
    const int glfwKey = toGlfwKey(key);
    return glfwKey >= 0 && glfwKey <= GLFW_KEY_LAST && keysDown_[glfwKey] != 0;
}

bool Engine::Impl::isKeyPressed(Engine::Key key) const{
    const int glfwKey = toGlfwKey(key);
    return glfwKey >= 0 && glfwKey <= GLFW_KEY_LAST && keysPressed_[glfwKey] != 0;
}

bool Engine::Impl::isMouseButtonDown(Engine::MouseButton button) const{
    const int glfwButton = toGlfwMouseButton(button);
    return glfwButton >= 0 &&
           glfwButton <= GLFW_MOUSE_BUTTON_LAST &&
           mouseButtonsDown_[glfwButton] != 0;
}

bool Engine::Impl::isMouseButtonPressed(Engine::MouseButton button) const{
    const int glfwButton = toGlfwMouseButton(button);
    return glfwButton >= 0 &&
           glfwButton <= GLFW_MOUSE_BUTTON_LAST &&
           mouseButtonsPressed_[glfwButton] != 0;
}

const MouseState& Engine::Impl::mouseState() const{
    return mouseState_;
}

bool Engine::Impl::rayTracingAvailable() const{
    return rayTracingAvailable_;
}

bool Engine::Impl::physicalDeviceExtensionAvailable(const char* name) const{
    uint32_t extensionCount = 0;
    if(vkEnumerateDeviceExtensionProperties(
           physicalDevice_,
           nullptr,
           &extensionCount,
           nullptr
       ) != VK_SUCCESS){
        return false;
    }

    std::vector<VkExtensionProperties> extensions(extensionCount);
    if(vkEnumerateDeviceExtensionProperties(
           physicalDevice_,
           nullptr,
           &extensionCount,
           extensions.data()
       ) != VK_SUCCESS){
        return false;
    }

    for(const VkExtensionProperties& extension : extensions){
        if(std::strcmp(extension.extensionName, name) == 0){
            return true;
        }
    }
    return false;
}

void Engine::Impl::initWindow(const EngineWindowProperties& windowProperties){
    glfwSetErrorCallback(glfwErrorCallback);

    if(glfwInit() != GLFW_TRUE){
        throw std::runtime_error("GLFW initialization failed");
    }
    glfwInitialized_ = true;

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, windowProperties.resizable ? GLFW_TRUE : GLFW_FALSE);
    const std::string title = windowProperties.title.empty()
        ? std::string("EngineG")
        : windowProperties.title;

    window_ = glfwCreateWindow(
        windowProperties.width,
        windowProperties.height,
        title.c_str(),
        nullptr,
        nullptr
    );
    if(window_ == nullptr){
        throw std::runtime_error("GLFW window creation failed");
    }

    int workX = 0;
    int workY = 0;
    int workWidth = 0;
    int workHeight = 0;
    if(GLFWmonitor* monitor = glfwGetPrimaryMonitor()){
        glfwGetMonitorWorkarea(monitor, &workX, &workY, &workWidth, &workHeight);
    }
    if(workWidth > 0 && workHeight > 0){
        const int maxX = workX + std::max(0, workWidth - windowProperties.width);
        const int maxY = workY + std::max(0, workHeight - windowProperties.height);
        const int centeredX = workX + std::max(0, (workWidth - windowProperties.width) / 2);
        const int centeredY = workY + std::max(0, (workHeight - windowProperties.height) / 2);
        const int x = windowProperties.x.has_value()
            ? std::clamp(*windowProperties.x, workX, maxX)
            : centeredX;
        const int y = windowProperties.y.has_value()
            ? std::clamp(*windowProperties.y, workY, maxY)
            : centeredY;
        glfwSetWindowPos(window_, x, y);
    }

    glfwSetWindowUserPointer(window_, this);
    glfwSetKeyCallback(window_, keyCallback);
    glfwSetMouseButtonCallback(window_, mouseButtonCallback);
    glfwSetCursorPosCallback(window_, cursorPositionCallback);
    glfwSetScrollCallback(window_, scrollCallback);
}

void Engine::Impl::startAudio(){
    if(audioInitialized_){
        return;
    }
    audioSystem_.start(
        properties_.audio,
        audioAssetRoot(imageAssetRoot_),
        std::string(),
        authoredAudioPipeline_.has_value()
            ? &*authoredAudioPipeline_
            : nullptr
    );
    appliedAudioPipeline_ = audioSystem_.pipeline();
    audioInitialized_ = true;
    audioSystem_.setPaused(paused_);
    ++audioEpoch_;
    if(!audioWarningLogged_ && !audioSystem_.startupWarning().empty()){
        audioWarningLogged_ = true;
        std::fprintf(stderr, "[audio] %s\n", audioSystem_.startupWarning().c_str());
    }
}

void Engine::Impl::restartAudio(bool preserveQualityOverride){
    const float previousMasterVolume = audioInitialized_
        ? audioSystem_.masterVolume()
        : properties_.audio.masterVolume;
    const bool previousMuted = audioInitialized_
        ? audioSystem_.muted()
        : properties_.audio.muted;
    const std::string previousQuality = audioInitialized_
        ? audioSystem_.acousticsQuality()
        : std::string();
    audioSystem_.stop();
    audioSystem_.start(
        properties_.audio,
        audioAssetRoot(imageAssetRoot_),
        std::string(),
        authoredAudioPipeline_.has_value()
            ? &*authoredAudioPipeline_
            : nullptr
    );
    appliedAudioPipeline_ = audioSystem_.pipeline();
    if(audioSystem_.available()){
        audioSystem_.setMasterVolume(previousMasterVolume);
        audioSystem_.setMuted(previousMuted);
        if(preserveQualityOverride && !previousQuality.empty()){
            audioSystem_.setAcousticsQuality(previousQuality);
        }
        audioSystem_.setPaused(paused_);
    }
    audioInitialized_ = true;
    ++audioEpoch_;
    if(!audioWarningLogged_ && !audioSystem_.startupWarning().empty()){
        audioWarningLogged_ = true;
        std::fprintf(stderr, "[audio] %s\n", audioSystem_.startupWarning().c_str());
    }
}

void Engine::Impl::setAudioPipelineConfig(const AudioPipeline& pipeline){
    if(authoredAudioPipeline_.has_value() &&
       sameAudioPipelineSettings(*authoredAudioPipeline_, pipeline)){
        return;
    }
    const bool sameAsApplied = appliedAudioPipeline_.has_value() &&
        sameAudioPipelineSettings(*appliedAudioPipeline_, pipeline);
    authoredAudioPipeline_ = pipeline;
    if(audioInitialized_ && !sameAsApplied){
        restartAudio(false);
    }
}

void Engine::Impl::collectAudioSnapshot(double deltaSeconds){
    if(!audioSystem_.available()){
        return;
    }
    AudioSceneSnapshot snapshot;
    snapshot.epoch = audioEpoch_;
    AudioCollectState state;
    state.snapshot = &snapshot;
    state.collectGeometry = audioSystem_.acousticsQuality() != "off";

    collectAudio3D(rootObject_, glm::mat4(1.0f), state);
    collectAudio2D(root2D_, snapshot);

    if(state.recorderCount > 1 && !warnedMultipleRecorders_){
        warnedMultipleRecorders_ = true;
        std::fprintf(stderr, "[audio] multiple recorder components found; using the first one\n");
    }
    if(state.recorderCount == 0 && previewCamera_ != nullptr){
        // Scene previews use the editor camera as a temporary recorder.
        snapshot.listener.valid = true;
        snapshot.listener.object = previewCamera_;
        AudioSourceDesc listenerTransform;
        setAudioSourceTransform(listenerTransform, toMatrix(previewCamera_->transform));
        snapshot.listener.position = listenerTransform.position;
        snapshot.listener.forward = listenerTransform.forward;
        snapshot.listener.up = listenerTransform.up;
    }

    bool needsAcoustics = false;
    for(const AudioSourceDesc& source : snapshot.sources){
        if(source.spatial && !source.clip.empty() &&
           (source.occlusion || source.reflections)){
            needsAcoustics = true;
            break;
        }
    }
    if(!needsAcoustics){
        snapshot.triangles.clear();
    }
    audioSystem_.updateScene(snapshot, deltaSeconds);
}

void Engine::Impl::initVulkan(){
    createInstance();
    setupDebugMessenger();
    createSurface();
    pickPhysicalDevice();
    createLogicalDevice();

    VkPhysicalDeviceProperties deviceProperties{};
    vkGetPhysicalDeviceProperties(physicalDevice_, &deviceProperties);
    skinPaletteAlignment_ = std::max<VkDeviceSize>(
        1,
        static_cast<VkDeviceSize>(deviceProperties.limits.minStorageBufferOffsetAlignment)
    );
    maxStorageBufferRange_ = deviceProperties.limits.maxStorageBufferRange;
    maxImageDimension2D_ = deviceProperties.limits.maxImageDimension2D;

    loadShaderConfigs();
    resolveSceneShaders(rootObject_);
    createSwapchain();
    createImageViews();
    depthFormat_ = findDepthFormat();
    createRenderPass();
    createDescriptorSetLayout();
    createShaderPipelines();
    createCommandPool();
    createTextureSampler();
    loadTextures(rootObject_);
    createDepthResources();
    createFramebuffers();
    createOitResources();
    createImageGraphPipelines();
    createSkyboxPipelines();
    createRayTracingResources();
    createFrameUniformBuffers();
    createDescriptorPool();
    createDescriptorSets();
    createCommandBuffers();
    createSyncObjects();
}

void Engine::Impl::createInstance(){
    VkApplicationInfo application{};
    application.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    application.pApplicationName = "EngineG";
    application.applicationVersion = VK_MAKE_VERSION(0, 0, 1);
    application.pEngineName = "EngineG";
    application.engineVersion = VK_MAKE_VERSION(0, 0, 1);
    uint32_t loaderVersion = VK_API_VERSION_1_0;
    const auto enumerateInstanceVersion =
        reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
            vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion")
        );
    if(enumerateInstanceVersion != nullptr &&
       enumerateInstanceVersion(&loaderVersion) != VK_SUCCESS){
        loaderVersion = VK_API_VERSION_1_0;
    }
    instanceApiVersion_ = loaderVersion >= VK_API_VERSION_1_2
        ? VK_API_VERSION_1_2
        : (loaderVersion >= VK_API_VERSION_1_1
            ? VK_API_VERSION_1_1
            : VK_API_VERSION_1_0);
    application.apiVersion = instanceApiVersion_;

    uint32_t glfwExtensionCount = 0;
    const char** glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwExtensionCount);
    if(glfwExtensions == nullptr || glfwExtensionCount == 0){
        throw std::runtime_error("GLFW did not report the required Vulkan instance extensions");
    }

    std::vector<const char*> extensions(glfwExtensions, glfwExtensions + glfwExtensionCount);
    validationEnabled_ = validationLayersAvailable() && instanceExtensionAvailable(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

    if(validationEnabled_){
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &application;
    createInfo.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    createInfo.ppEnabledExtensionNames = extensions.data();

    if(validationEnabled_){
        createInfo.enabledLayerCount = 1;
        createInfo.ppEnabledLayerNames = &kValidationLayerName;
    }

    checkVk(vkCreateInstance(&createInfo, nullptr, &instance_), "vkCreateInstance");
}

bool Engine::Impl::validationLayersAvailable() const{
    uint32_t layerCount = 0;
    checkVk(vkEnumerateInstanceLayerProperties(&layerCount, nullptr), "vkEnumerateInstanceLayerProperties");

    std::vector<VkLayerProperties> layers(layerCount);
    checkVk(vkEnumerateInstanceLayerProperties(&layerCount, layers.data()), "vkEnumerateInstanceLayerProperties");

    for(const VkLayerProperties& layer : layers){
        if(std::strcmp(layer.layerName, kValidationLayerName) == 0){
            return true;
        }
    }

    std::fprintf(stderr, "[engine] Vulkan validation layer not found; continuing without validation\n");
    return false;
}

bool Engine::Impl::instanceExtensionAvailable(const char* name) const{
    uint32_t extensionCount = 0;
    checkVk(
        vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr),
        "vkEnumerateInstanceExtensionProperties"
    );

    std::vector<VkExtensionProperties> extensions(extensionCount);
    checkVk(
        vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, extensions.data()),
        "vkEnumerateInstanceExtensionProperties"
    );

    for(const VkExtensionProperties& extension : extensions){
        if(std::strcmp(extension.extensionName, name) == 0){
            return true;
        }
    }

    return false;
}

void Engine::Impl::setupDebugMessenger(){
    if(!validationEnabled_){
        return;
    }

    const auto createMessenger = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT")
    );

    if(createMessenger == nullptr){
        validationEnabled_ = false;
        return;
    }

    VkDebugUtilsMessengerCreateInfoEXT createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    createInfo.messageSeverity =
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    createInfo.messageType =
        VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    createInfo.pfnUserCallback = debugCallback;

    checkVk(createMessenger(instance_, &createInfo, nullptr, &debugMessenger_), "vkCreateDebugUtilsMessengerEXT");
}

void Engine::Impl::createSurface(){
    checkVk(glfwCreateWindowSurface(instance_, window_, nullptr, &surface_), "glfwCreateWindowSurface");
}

void Engine::Impl::pickPhysicalDevice(){
    uint32_t deviceCount = 0;
    checkVk(vkEnumeratePhysicalDevices(instance_, &deviceCount, nullptr), "vkEnumeratePhysicalDevices");

    if(deviceCount == 0){
        throw std::runtime_error("No Vulkan physical devices found");
    }

    std::vector<VkPhysicalDevice> devices(deviceCount);
    checkVk(vkEnumeratePhysicalDevices(instance_, &deviceCount, devices.data()), "vkEnumeratePhysicalDevices");

    VkPhysicalDevice chosenDevice = VK_NULL_HANDLE;
    QueueFamilyIndices chosenFamilies;
    int chosenScore = -1;

    for(VkPhysicalDevice device : devices){
        if(!deviceSupportsSwapchain(device)){
            continue;
        }

        const QueueFamilyIndices families = findQueueFamilies(device, surface_);
        if(!families.complete() || families.graphics != families.present){
            continue;
        }

        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(device, &properties);

        const int score = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 1000 : 1;

        if(score > chosenScore){
            chosenScore = score;
            chosenDevice = device;
            chosenFamilies = families;
        }
    }

    if(chosenDevice == VK_NULL_HANDLE){
        throw std::runtime_error("No Vulkan device supports graphics, presentation and VK_KHR_swapchain");
    }

    physicalDevice_ = chosenDevice;
    graphicsFamily_ = chosenFamilies.graphics;

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physicalDevice_, &properties);
    std::printf("[engine] device: %s\n", properties.deviceName);
}

bool Engine::Impl::deviceSupportsSwapchain(VkPhysicalDevice device) const{
    uint32_t extensionCount = 0;
    checkVk(
        vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, nullptr),
        "vkEnumerateDeviceExtensionProperties"
    );

    std::vector<VkExtensionProperties> extensions(extensionCount);
    checkVk(
        vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, extensions.data()),
        "vkEnumerateDeviceExtensionProperties"
    );

    for(const VkExtensionProperties& extension : extensions){
        if(std::strcmp(extension.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0){
            return true;
        }
    }

    return false;
}

void Engine::Impl::createLogicalDevice(){
    const float queuePriority = 1.0f;

    VkDeviceQueueCreateInfo queueCreateInfo{};
    queueCreateInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueCreateInfo.queueFamilyIndex = graphicsFamily_;
    queueCreateInfo.queueCount = 1;
    queueCreateInfo.pQueuePriorities = &queuePriority;

    VkPhysicalDeviceFeatures supportedFeatures{};
    vkGetPhysicalDeviceFeatures(physicalDevice_, &supportedFeatures);

    if(!supportedFeatures.independentBlend){
        throw std::runtime_error("Device does not support independent blending, required by OIT");
    }
    if(!supportedFeatures.shaderSampledImageArrayDynamicIndexing){
        throw std::runtime_error(
            "Device does not support dynamic indexing of sampled image arrays, "
            "required by the mesh and ray-tracing shaders"
        );
    }

    VkPhysicalDeviceFeatures enabledFeatures{};
    enabledFeatures.independentBlend = VK_TRUE;
    enabledFeatures.shaderSampledImageArrayDynamicIndexing = VK_TRUE;

    VkPhysicalDeviceProperties deviceProperties{};
    vkGetPhysicalDeviceProperties(physicalDevice_, &deviceProperties);

    bool wantHardwareRayTracing =
        instanceApiVersion_ >= VK_API_VERSION_1_2 &&
        deviceProperties.apiVersion >= VK_API_VERSION_1_2 &&
        physicalDeviceExtensionAvailable(
            VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME
        ) &&
        physicalDeviceExtensionAvailable(
            VK_KHR_RAY_QUERY_EXTENSION_NAME
        ) &&
        physicalDeviceExtensionAvailable(
            VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME
        );

    if(wantHardwareRayTracing){
        VkFormatProperties vertexFormatProperties{};
        vkGetPhysicalDeviceFormatProperties(
            physicalDevice_,
            VK_FORMAT_R32G32B32_SFLOAT,
            &vertexFormatProperties
        );
        if((vertexFormatProperties.bufferFeatures &
            VK_FORMAT_FEATURE_ACCELERATION_STRUCTURE_VERTEX_BUFFER_BIT_KHR) == 0){
            wantHardwareRayTracing = false;
        }
    }

    if(wantHardwareRayTracing){
        VkPhysicalDeviceVulkan12Features supportedVulkan12{};
        supportedVulkan12.sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        VkPhysicalDeviceAccelerationStructureFeaturesKHR
            supportedAcceleration{};
        supportedAcceleration.sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
        VkPhysicalDeviceRayQueryFeaturesKHR supportedRayQuery{};
        supportedRayQuery.sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
        VkPhysicalDeviceFeatures2 supportedFeatures2{};
        supportedFeatures2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        supportedFeatures2.pNext = &supportedVulkan12;
        supportedVulkan12.pNext = &supportedAcceleration;
        supportedAcceleration.pNext = &supportedRayQuery;
        vkGetPhysicalDeviceFeatures2(physicalDevice_, &supportedFeatures2);

        wantHardwareRayTracing =
            supportedVulkan12.bufferDeviceAddress &&
            supportedAcceleration.accelerationStructure &&
            supportedRayQuery.rayQuery;

        if(wantHardwareRayTracing){
            VkPhysicalDeviceAccelerationStructurePropertiesKHR
                accelerationProperties{};
            accelerationProperties.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;
            VkPhysicalDeviceProperties2 properties2{};
            properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
            properties2.pNext = &accelerationProperties;
            vkGetPhysicalDeviceProperties2(physicalDevice_, &properties2);
            rtScratchAlignment_ = std::max(
                accelerationProperties.minAccelerationStructureScratchOffsetAlignment,
                1u
            );
        }
    }

    std::vector<const char*> deviceExtensions{
        VK_KHR_SWAPCHAIN_EXTENSION_NAME
    };
    if(wantHardwareRayTracing){
        deviceExtensions.push_back(
            VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME
        );
        deviceExtensions.push_back(
            VK_KHR_RAY_QUERY_EXTENSION_NAME
        );
        deviceExtensions.push_back(
            VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME
        );
    }

    VkDeviceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    createInfo.queueCreateInfoCount = 1;
    createInfo.pQueueCreateInfos = &queueCreateInfo;
    createInfo.enabledExtensionCount =
        static_cast<uint32_t>(deviceExtensions.size());
    createInfo.ppEnabledExtensionNames = deviceExtensions.data();

    VkPhysicalDeviceVulkan12Features enabledVulkan12{};
    enabledVulkan12.sType =
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    VkPhysicalDeviceAccelerationStructureFeaturesKHR
        enabledAcceleration{};
    enabledAcceleration.sType =
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
    VkPhysicalDeviceRayQueryFeaturesKHR enabledRayQuery{};
    enabledRayQuery.sType =
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
    VkPhysicalDeviceFeatures2 enabledFeatures2{};
    enabledFeatures2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    if(wantHardwareRayTracing){
        enabledVulkan12.bufferDeviceAddress = VK_TRUE;
        enabledAcceleration.accelerationStructure = VK_TRUE;
        enabledRayQuery.rayQuery = VK_TRUE;
        enabledFeatures2.features = enabledFeatures;
        enabledFeatures2.pNext = &enabledVulkan12;
        enabledVulkan12.pNext = &enabledAcceleration;
        enabledAcceleration.pNext = &enabledRayQuery;
        createInfo.pNext = &enabledFeatures2;
    }else{
        createInfo.pEnabledFeatures = &enabledFeatures;
    }

    checkVk(vkCreateDevice(physicalDevice_, &createInfo, nullptr, &device_), "vkCreateDevice");
    vkGetDeviceQueue(device_, graphicsFamily_, 0, &graphicsQueue_);

    hardwareRayTracingAvailable_ = false;
    if(wantHardwareRayTracing){
        getBufferDeviceAddress_ =
            reinterpret_cast<PFN_vkGetBufferDeviceAddress>(
                vkGetDeviceProcAddr(device_, "vkGetBufferDeviceAddress")
            );
        createAccelerationStructure_ =
            reinterpret_cast<PFN_vkCreateAccelerationStructureKHR>(
                vkGetDeviceProcAddr(device_, "vkCreateAccelerationStructureKHR")
            );
        destroyAccelerationStructure_ =
            reinterpret_cast<PFN_vkDestroyAccelerationStructureKHR>(
                vkGetDeviceProcAddr(device_, "vkDestroyAccelerationStructureKHR")
            );
        getAccelerationStructureBuildSizes_ =
            reinterpret_cast<PFN_vkGetAccelerationStructureBuildSizesKHR>(
                vkGetDeviceProcAddr(device_, "vkGetAccelerationStructureBuildSizesKHR")
            );
        cmdBuildAccelerationStructures_ =
            reinterpret_cast<PFN_vkCmdBuildAccelerationStructuresKHR>(
                vkGetDeviceProcAddr(device_, "vkCmdBuildAccelerationStructuresKHR")
            );
        getAccelerationStructureDeviceAddress_ =
            reinterpret_cast<PFN_vkGetAccelerationStructureDeviceAddressKHR>(
                vkGetDeviceProcAddr(device_, "vkGetAccelerationStructureDeviceAddressKHR")
            );
        hardwareRayTracingAvailable_ =
            getBufferDeviceAddress_ != nullptr &&
            createAccelerationStructure_ != nullptr &&
            destroyAccelerationStructure_ != nullptr &&
            getAccelerationStructureBuildSizes_ != nullptr &&
            cmdBuildAccelerationStructures_ != nullptr &&
            getAccelerationStructureDeviceAddress_ != nullptr;
        if(!hardwareRayTracingAvailable_){
            std::fprintf(
                stderr,
                "[engine] hardware ray tracing is unavailable; "
                "falling back to the software ray tracer\n"
            );
        }
    }
}

void Engine::Impl::loadShaderConfigs(){
    const std::filesystem::path shaderDirectory = findShaderDirectory();

    std::vector<std::filesystem::path> configFiles;

    for(const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(shaderDirectory)){
        if(entry.is_regular_file() && entry.path().extension() == ".json"){
            configFiles.push_back(entry.path());
        }
    }

    std::sort(configFiles.begin(), configFiles.end());

    for(const std::filesystem::path& configPath : configFiles){
        std::ifstream configFile(configPath, std::ios::binary);

        if(!configFile){
            throw std::runtime_error("Failed to open shader config: " + configPath.string());
        }

        std::ostringstream content;
        content << configFile.rdbuf();

        ShaderConfig shaderConfig{};

        try{
            shaderConfig = ShaderConfig::fromJson(content.str());
        }catch(const std::exception& exception){
            throw std::runtime_error(
                "Failed to parse shader config " + configPath.string() + ": " + exception.what()
            );
        }

        shaderConfig.name = configPath.filename().string();
        if(!shaderConfig.vertexFile.empty()){
            shaderConfig.vertexPath = resolveShaderPath(
                configPath,
                shaderConfig.vertexFile
            );
        }
        if(!shaderConfig.fragmentFile.empty()){
            shaderConfig.fragmentPath = resolveShaderPath(
                configPath,
                shaderConfig.fragmentFile
            );
        }
        if(!shaderConfig.raytracingFile.empty()){
            try{
                shaderConfig.raytracingPath = resolveShaderPath(
                    configPath,
                    shaderConfig.raytracingFile
                );
            }catch(const std::exception& exception){
                std::fprintf(
                    stderr,
                    "[engine] shader %s: ray tracing disabled: %s\n",
                    configPath.filename().string().c_str(),
                    exception.what()
                );
                shaderConfig.raytracingFile.clear();
                shaderConfig.raytracingPath.clear();
            }
        }

        if(!shaderConfig.skinVertexFile.empty()){
            try{
                shaderConfig.skinVertexPath = resolveShaderPath(
                    configPath,
                    shaderConfig.skinVertexFile
                );
                shaderConfig.skinFragmentPath = shaderConfig.skinFragmentFile.empty()
                    ? shaderConfig.fragmentPath
                    : resolveShaderPath(configPath, shaderConfig.skinFragmentFile);
            }catch(const std::exception& exception){
                std::fprintf(
                    stderr,
                    "[engine] shader %s: skinning disabled: %s\n",
                    configPath.filename().string().c_str(),
                    exception.what()
                );
                shaderConfig.skinVertexFile.clear();
                shaderConfig.skinFragmentFile.clear();
                shaderConfig.skinVertexPath.clear();
                shaderConfig.skinFragmentPath.clear();
            }
        }

        const size_t index = shaders_.size();
        shaders_.push_back(shaderConfig);

        shaderIndexByFile_[shaderConfig.name] = index;
        shaderIndexByFile_[configPath.lexically_normal().string()] = index;
    }

    if(shaders_.empty()){
        throw std::runtime_error("No .json shader config files found in " + shaderDirectory.string());
    }

    std::printf("[engine] shaders: %u\n", static_cast<uint32_t>(shaders_.size()));
}

size_t Engine::Impl::resolveShaderIndex(ShaderProp& shaderProp){
    if(shaderProp.shader.index < shaders_.size() &&
       shaders_[shaderProp.shader.index].hasRasterShader()){
        return shaderProp.shader.index;
    }

    shaderProp.shader.index = kInvalidShaderIndex;

    if(shaderProp.shader.configFile.empty()){
        return kInvalidShaderIndex;
    }

    auto found = shaderIndexByFile_.find(shaderProp.shader.configFile);

    if(found == shaderIndexByFile_.end()){
        const std::string filename = std::filesystem::path(shaderProp.shader.configFile).filename().string();
        found = shaderIndexByFile_.find(filename);
    }

    if(found == shaderIndexByFile_.end()){
        if(warnedShaderFiles_.insert(shaderProp.shader.configFile).second){
            std::fprintf(stderr, "[engine] shader config not found: %s\n", shaderProp.shader.configFile.c_str());
        }

        return kInvalidShaderIndex;
    }

    if(!shaders_[found->second].hasRasterShader()){
        if(warnedShaderFiles_.insert(shaderProp.shader.configFile).second){
            std::fprintf(
                stderr,
                "[engine] shader config has no vertex/fragment pipeline: %s\n",
                shaderProp.shader.configFile.c_str()
            );
        }
        return kInvalidShaderIndex;
    }

    shaderProp.shader.index = found->second;
    return found->second;
}

VkPipeline Engine::Impl::resolveRayTracingPipeline(
    const std::string& configName
){
    const VkPipeline builtinPipeline =
        hardwareRayTracingAvailable_ &&
        rtHardwarePipeline_ != VK_NULL_HANDLE
            ? rtHardwarePipeline_
            : rtPipeline_;

    if(configName.empty()){
        return builtinPipeline;
    }

    auto found = shaderIndexByFile_.find(configName);
    if(found == shaderIndexByFile_.end()){
        const std::string filename =
            std::filesystem::path(configName).filename().string();
        found = shaderIndexByFile_.find(filename);
    }

    if(found != shaderIndexByFile_.end() &&
       found->second < shaders_.size() &&
       found->second < rtShaderPipelines_.size() &&
       rtShaderPipelines_[found->second] != VK_NULL_HANDLE){
        return rtShaderPipelines_[found->second];
    }

    if(warnedRayTracingShaderFiles_.insert(configName).second){
        std::fprintf(
            stderr,
            "[engine] ray tracing shader '%s' is unavailable; "
            "using the built-in ray-tracing shader\n",
            configName.c_str()
        );
    }
    return builtinPipeline;
}

void Engine::Impl::resolveSceneShaders(BasicObject* object){
    if(object == nullptr){
        return;
    }

    if(ShaderProp* shaderProp = dynamic_cast<ShaderProp*>(object)){
        resolveShaderIndex(*shaderProp);
    }

    for(BasicObject* child : object->const_children){
        resolveSceneShaders(child);
    }

    for(BasicObject* child : object->dynamic_children){
        resolveSceneShaders(child);
    }
}

void Engine::Impl::createSwapchain(){
    VkSurfaceCapabilitiesKHR capabilities{};
    checkVk(
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice_, surface_, &capabilities),
        "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"
    );

    uint32_t formatCount = 0;
    checkVk(
        vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &formatCount, nullptr),
        "vkGetPhysicalDeviceSurfaceFormatsKHR"
    );

    if(formatCount == 0){
        throw std::runtime_error("Vulkan surface reports no formats");
    }

    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    checkVk(
        vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &formatCount, formats.data()),
        "vkGetPhysicalDeviceSurfaceFormatsKHR"
    );
    const VkSurfaceFormatKHR surfaceFormat = chooseSurfaceFormat(formats);

    VkExtent2D extent = capabilities.currentExtent;
    if(extent.width == std::numeric_limits<uint32_t>::max()){
        int framebufferWidth = 0;
        int framebufferHeight = 0;
        glfwGetFramebufferSize(window_, &framebufferWidth, &framebufferHeight);

        extent.width = std::clamp(
            static_cast<uint32_t>(framebufferWidth),
            capabilities.minImageExtent.width,
            capabilities.maxImageExtent.width
        );
        extent.height = std::clamp(
            static_cast<uint32_t>(framebufferHeight),
            capabilities.minImageExtent.height,
            capabilities.maxImageExtent.height
        );
    }

    uint32_t imageCount = capabilities.minImageCount + 1;
    if(capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount){
        imageCount = capabilities.maxImageCount;
    }

    VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if((capabilities.supportedCompositeAlpha & compositeAlpha) == 0){
        const VkCompositeAlphaFlagBitsKHR fallbacks[] = {
            VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
            VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
            VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR
        };

        for(VkCompositeAlphaFlagBitsKHR fallback : fallbacks){
            if((capabilities.supportedCompositeAlpha & fallback) != 0){
                compositeAlpha = fallback;
                break;
            }
        }
    }

    VkSwapchainCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    createInfo.surface = surface_;
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = surfaceFormat.format;
    createInfo.imageColorSpace = surfaceFormat.colorSpace;
    createInfo.imageExtent = extent;
    createInfo.imageArrayLayers = 1;
    createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    createInfo.preTransform = capabilities.currentTransform;
    createInfo.compositeAlpha = compositeAlpha;
    createInfo.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    createInfo.clipped = VK_TRUE;
    createInfo.oldSwapchain = VK_NULL_HANDLE;

    checkVk(vkCreateSwapchainKHR(device_, &createInfo, nullptr, &swapchain_), "vkCreateSwapchainKHR");

    uint32_t swapchainImageCount = 0;
    checkVk(vkGetSwapchainImagesKHR(device_, swapchain_, &swapchainImageCount, nullptr), "vkGetSwapchainImagesKHR");

    if(swapchainImageCount == 0){
        throw std::runtime_error("Vulkan swapchain returned no images");
    }

    swapchainImages_.resize(swapchainImageCount);
    checkVk(
        vkGetSwapchainImagesKHR(device_, swapchain_, &swapchainImageCount, swapchainImages_.data()),
        "vkGetSwapchainImagesKHR"
    );

    swapchainFormat_ = surfaceFormat.format;
    swapchainExtent_ = extent;

    std::printf("[engine] swapchain: %ux%u, %u images\n", extent.width, extent.height, swapchainImageCount);
}

void Engine::Impl::createImageViews(){
    swapchainImageViews_.resize(swapchainImages_.size(), VK_NULL_HANDLE);

    for(size_t index = 0; index < swapchainImages_.size(); ++index){
        VkImageViewCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        createInfo.image = swapchainImages_[index];
        createInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        createInfo.format = swapchainFormat_;
        createInfo.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        createInfo.subresourceRange.baseMipLevel = 0;
        createInfo.subresourceRange.levelCount = 1;
        createInfo.subresourceRange.baseArrayLayer = 0;
        createInfo.subresourceRange.layerCount = 1;

        checkVk(vkCreateImageView(device_, &createInfo, nullptr, &swapchainImageViews_[index]), "vkCreateImageView");
    }
}

VkFormat Engine::Impl::findDepthFormat() const{
    return findSupportedFormat(
        {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D16_UNORM},
        VK_IMAGE_TILING_OPTIMAL,
        VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT
    );
}

VkFormat Engine::Impl::findSupportedFormat(
    const std::vector<VkFormat>& candidates,
    VkImageTiling tiling,
    VkFormatFeatureFlags features
) const{
    for(VkFormat format : candidates){
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice_, format, &properties);

        if(tiling == VK_IMAGE_TILING_LINEAR && (properties.linearTilingFeatures & features) == features){
            return format;
        }

        if(tiling == VK_IMAGE_TILING_OPTIMAL && (properties.optimalTilingFeatures & features) == features){
            return format;
        }
    }

    throw std::runtime_error("No supported depth format found");
}

void Engine::Impl::createRenderPass(){
    VkAttachmentDescription colorAttachment{};
    colorAttachment.format = swapchainFormat_;
    colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkAttachmentDescription depthAttachment{};
    depthAttachment.format = depthFormat_;
    depthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorReference{};
    colorReference.attachment = 0;
    colorReference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkAttachmentReference depthReference{};
    depthReference.attachment = 1;
    depthReference.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorReference;
    subpass.pDepthStencilAttachment = &depthReference;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependency.dstStageMask =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependency.srcAccessMask = 0;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    const VkAttachmentDescription attachments[] = {colorAttachment, depthAttachment};

    VkRenderPassCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    createInfo.attachmentCount = 2;
    createInfo.pAttachments = attachments;
    createInfo.subpassCount = 1;
    createInfo.pSubpasses = &subpass;
    createInfo.dependencyCount = 1;
    createInfo.pDependencies = &dependency;

    checkVk(vkCreateRenderPass(device_, &createInfo, nullptr, &renderPass_), "vkCreateRenderPass");
}

void Engine::Impl::createDescriptorSetLayout(){
    VkDescriptorSetLayoutBinding bindings[6]{};

    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags =
        VK_SHADER_STAGE_VERTEX_BIT |
        VK_SHADER_STAGE_FRAGMENT_BIT |
        VK_SHADER_STAGE_COMPUTE_BIT;

    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;

    bindings[2].binding = 2;
    bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    bindings[2].descriptorCount = kMaxTextures;
    bindings[2].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;

    bindings[3].binding = 3;
    bindings[3].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    bindings[3].descriptorCount = kMaxTextures;
    bindings[3].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;

    bindings[4].binding = 4;
    bindings[4].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    bindings[4].descriptorCount = kMaxTextures;
    bindings[4].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;

    bindings[5].binding = 5;
    bindings[5].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    bindings[5].descriptorCount = 1;
    bindings[5].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;

    VkDescriptorSetLayoutCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    createInfo.bindingCount = 6;
    createInfo.pBindings = bindings;

    checkVk(
        vkCreateDescriptorSetLayout(device_, &createInfo, nullptr, &descriptorSetLayout_),
        "vkCreateDescriptorSetLayout"
    );

    VkDescriptorSetLayoutBinding skinBindings[2]{};

    skinBindings[0].binding = 0;
    skinBindings[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    skinBindings[0].descriptorCount = 1;
    skinBindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;

    skinBindings[1].binding = 1;
    skinBindings[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    skinBindings[1].descriptorCount = 1;
    skinBindings[1].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;

    VkDescriptorSetLayoutCreateInfo skinCreateInfo{};
    skinCreateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    skinCreateInfo.bindingCount = 2;
    skinCreateInfo.pBindings = skinBindings;

    checkVk(
        vkCreateDescriptorSetLayout(device_, &skinCreateInfo, nullptr, &skinDescriptorSetLayout_),
        "vkCreateDescriptorSetLayout(skin)"
    );
}

void Engine::Impl::createShaderPipelines(){
    if(shaders_.empty()){
        throw std::runtime_error("No shader configs were loaded");
    }

    VkVertexInputBindingDescription bindings[2]{};
    bindings[0].binding = 0;
    bindings[0].stride = static_cast<uint32_t>(sizeof(Vertex));
    bindings[0].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    bindings[1].binding = 1;
    bindings[1].stride = static_cast<uint32_t>(sizeof(GpuInfluenceRange));
    bindings[1].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attributes[4]{};
    attributes[0].location = 0;
    attributes[0].binding = 0;
    attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[0].offset = 0;

    attributes[1].location = 1;
    attributes[1].binding = 0;
    attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[1].offset = static_cast<uint32_t>(sizeof(glm::vec3));

    attributes[2].location = 2;
    attributes[2].binding = 0;
    attributes[2].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[2].offset = static_cast<uint32_t>(sizeof(glm::vec3) * 2);

    attributes[3].location = 3;
    attributes[3].binding = 1;
    attributes[3].format = VK_FORMAT_R32G32_UINT;
    attributes[3].offset = 0;

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &bindings[0];
    vertexInput.vertexAttributeDescriptionCount = 3;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineVertexInputStateCreateInfo skinnedVertexInput{};
    skinnedVertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    skinnedVertexInput.vertexBindingDescriptionCount = 2;
    skinnedVertexInput.pVertexBindingDescriptions = bindings;
    skinnedVertexInput.vertexAttributeDescriptionCount = 4;
    skinnedVertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    inputAssembly.primitiveRestartEnable = VK_FALSE;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.depthClampEnable = VK_FALSE;
    rasterization.rasterizerDiscardEnable = VK_FALSE;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.depthBiasEnable = VK_FALSE;
    rasterization.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    depthStencil.depthBoundsTestEnable = VK_FALSE;
    depthStencil.stencilTestEnable = VK_FALSE;
    depthStencil.minDepthBounds = 0.0f;
    depthStencil.maxDepthBounds = 1.0f;

    VkPipelineColorBlendAttachmentState colorBlendAttachment{};
    colorBlendAttachment.blendEnable = VK_FALSE;
    colorBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    colorBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    colorBlendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
    colorBlendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    colorBlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    colorBlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
    colorBlendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT |
        VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT |
        VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.logicOpEnable = VK_FALSE;
    colorBlending.attachmentCount = 1;
    colorBlending.pAttachments = &colorBlendAttachment;

    const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};

    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    VkPushConstantRange pushConstantRange{};
    pushConstantRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pushConstantRange.offset = 0;
    pushConstantRange.size = sizeof(PushConstants);

    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &descriptorSetLayout_;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushConstantRange;

    checkVk(vkCreatePipelineLayout(device_, &layoutInfo, nullptr, &pipelineLayout_), "vkCreatePipelineLayout");

    VkDescriptorSetLayout skinnedSetLayouts[] = {descriptorSetLayout_, skinDescriptorSetLayout_};
    VkPipelineLayoutCreateInfo skinnedLayoutInfo = layoutInfo;
    skinnedLayoutInfo.setLayoutCount = 2;
    skinnedLayoutInfo.pSetLayouts = skinnedSetLayouts;

    checkVk(
        vkCreatePipelineLayout(device_, &skinnedLayoutInfo, nullptr, &skinnedPipelineLayout_),
        "vkCreatePipelineLayout(skin)"
    );

    shaderPipelines_.assign(shaders_.size(), VK_NULL_HANDLE);
    transparentShaderPipelines_.assign(shaders_.size(), VK_NULL_HANDLE);
    transparentBackShaderPipelines_.assign(shaders_.size(), VK_NULL_HANDLE);
    skinnedShaderPipelines_.assign(shaders_.size(), VK_NULL_HANDLE);
    skinnedTransparentShaderPipelines_.assign(shaders_.size(), VK_NULL_HANDLE);
    skinnedTransparentBackShaderPipelines_.assign(shaders_.size(), VK_NULL_HANDLE);

    auto createGraphicsPipeline = [&](
        VkPipelineLayout layout,
        const VkPipelineVertexInputStateCreateInfo& input,
        VkShaderModule vertexShader,
        VkShaderModule fragmentShader,
        bool blend,
        VkCullModeFlags cullMode,
        bool depthWrite
    ) -> VkPipeline {
        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vertexShader;
        stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fragmentShader;
        stages[1].pName = "main";

        VkPipelineColorBlendAttachmentState blendState = colorBlendAttachment;
        blendState.blendEnable = blend ? VK_TRUE : VK_FALSE;
        VkPipelineColorBlendStateCreateInfo blending = colorBlending;
        blending.pAttachments = &blendState;

        VkPipelineDepthStencilStateCreateInfo depthState = depthStencil;
        depthState.depthWriteEnable = depthWrite ? VK_TRUE : VK_FALSE;

        VkPipelineRasterizationStateCreateInfo rasterState = rasterization;
        rasterState.cullMode = cullMode;

        VkGraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2;
        pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &input;
        pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState;
        pipelineInfo.pRasterizationState = &rasterState;
        pipelineInfo.pMultisampleState = &multisampling;
        pipelineInfo.pDepthStencilState = &depthState;
        pipelineInfo.pColorBlendState = &blending;
        pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = layout;
        pipelineInfo.renderPass = renderPass_;
        pipelineInfo.subpass = 0;

        VkPipeline pipeline = VK_NULL_HANDLE;

        checkVk(
            vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline),
            "vkCreateGraphicsPipelines"
        );

        return pipeline;
    };

    for(size_t shaderIndex = 0; shaderIndex < shaders_.size(); ++shaderIndex){
        const ShaderConfig& shaderConfig = shaders_[shaderIndex];
        if(!shaderConfig.hasRasterShader()){
            continue;
        }
        const std::vector<uint32_t> vertexCode = readSpirv(shaderConfig.vertexPath);
        const std::vector<uint32_t> fragmentCode = readSpirv(shaderConfig.fragmentPath);

        const VkShaderModule vertexShader = createShaderModule(vertexCode.data(), vertexCode.size());
        const VkShaderModule fragmentShader = createShaderModule(fragmentCode.data(), fragmentCode.size());

        shaderPipelines_[shaderIndex] = createGraphicsPipeline(
            pipelineLayout_,
            vertexInput,
            vertexShader,
            fragmentShader,
            false,
            VK_CULL_MODE_NONE,
            true
        );
        transparentBackShaderPipelines_[shaderIndex] = createGraphicsPipeline(
            pipelineLayout_,
            vertexInput,
            vertexShader,
            fragmentShader,
            true,
            VK_CULL_MODE_FRONT_BIT,
            true
        );
        transparentShaderPipelines_[shaderIndex] = createGraphicsPipeline(
            pipelineLayout_,
            vertexInput,
            vertexShader,
            fragmentShader,
            true,
            VK_CULL_MODE_BACK_BIT,
            true
        );

        if(shaderConfig.hasSkinning()){
            const std::vector<uint32_t> skinVertexCode = readSpirv(shaderConfig.skinVertexPath);
            const VkShaderModule skinVertexShader = createShaderModule(
                skinVertexCode.data(),
                skinVertexCode.size()
            );
            VkShaderModule skinFragmentShader = fragmentShader;
            bool ownSkinFragmentShader = false;

            if(shaderConfig.skinFragmentPath != shaderConfig.fragmentPath){
                const std::vector<uint32_t> skinFragmentCode = readSpirv(shaderConfig.skinFragmentPath);
                skinFragmentShader = createShaderModule(
                    skinFragmentCode.data(),
                    skinFragmentCode.size()
                );
                ownSkinFragmentShader = true;
            }

            skinnedShaderPipelines_[shaderIndex] = createGraphicsPipeline(
                skinnedPipelineLayout_,
                skinnedVertexInput,
                skinVertexShader,
                skinFragmentShader,
                false,
                VK_CULL_MODE_NONE,
                true
            );
            skinnedTransparentBackShaderPipelines_[shaderIndex] = createGraphicsPipeline(
                skinnedPipelineLayout_,
                skinnedVertexInput,
                skinVertexShader,
                skinFragmentShader,
                true,
                VK_CULL_MODE_FRONT_BIT,
                true
            );
            skinnedTransparentShaderPipelines_[shaderIndex] = createGraphicsPipeline(
                skinnedPipelineLayout_,
                skinnedVertexInput,
                skinVertexShader,
                skinFragmentShader,
                true,
                VK_CULL_MODE_BACK_BIT,
                true
            );

            vkDestroyShaderModule(device_, skinVertexShader, nullptr);

            if(ownSkinFragmentShader){
                vkDestroyShaderModule(device_, skinFragmentShader, nullptr);
            }
        }

        vkDestroyShaderModule(device_, vertexShader, nullptr);
        vkDestroyShaderModule(device_, fragmentShader, nullptr);
    }
}

VkShaderModule Engine::Impl::createShaderModule(const uint32_t* code, size_t size) const{
    VkShaderModuleCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    createInfo.codeSize = size * sizeof(uint32_t);
    createInfo.pCode = code;

    VkShaderModule module = VK_NULL_HANDLE;
    checkVk(vkCreateShaderModule(device_, &createInfo, nullptr, &module), "vkCreateShaderModule");

    return module;
}

void Engine::Impl::createCommandPool(){
    VkCommandPoolCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    createInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    createInfo.queueFamilyIndex = graphicsFamily_;

    checkVk(vkCreateCommandPool(device_, &createInfo, nullptr, &commandPool_), "vkCreateCommandPool");
}

void Engine::Impl::createTextureSampler(){
    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.anisotropyEnable = VK_FALSE;
    samplerInfo.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
    samplerInfo.unnormalizedCoordinates = VK_FALSE;
    samplerInfo.compareEnable = VK_FALSE;
    samplerInfo.compareOp = VK_COMPARE_OP_ALWAYS;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    samplerInfo.minLod = 0.0f;
    samplerInfo.maxLod = VK_LOD_CLAMP_NONE;

    checkVk(vkCreateSampler(device_, &samplerInfo, nullptr, &textureSampler_), "vkCreateSampler");

    VkSamplerCreateInfo nearestInfo = samplerInfo;
    nearestInfo.magFilter = VK_FILTER_NEAREST;
    nearestInfo.minFilter = VK_FILTER_NEAREST;
    nearestInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    checkVk(
        vkCreateSampler(device_, &nearestInfo, nullptr, &nearestTextureSampler_),
        "vkCreateSampler(nearest)"
    );

    stbi_set_flip_vertically_on_load(1);
}

void Engine::Impl::loadTextures(BasicObject* object){
    const uint8_t whitePixel[4] = {255, 255, 255, 255};
    const uint8_t flatNormal[4] = {128, 128, 255, 255};
    const uint8_t defaultOrm[4] = {255, 255, 0, 255};

    textureLimitWarning_ = false;
    currentTextureObject_ = nullptr;
    textureLimitObjects_.clear();
    uploadTexturePixels(whitePixel, 1, 1, "", TextureRole::Albedo);
    uploadTexturePixels(flatNormal, 1, 1, "", TextureRole::Normal);
    uploadTexturePixels(defaultOrm, 1, 1, "", TextureRole::Orm);

    loadTexturesRecursive(object);
}

void Engine::Impl::loadTexturesRecursive(BasicObject* object){
    if(object == nullptr){
        return;
    }

    if(MeshProp* meshProp = dynamic_cast<MeshProp*>(object)){
        const Mesh& mesh = meshProp->mesh;
        const BasicObject* previousTextureObject = currentTextureObject_;
        currentTextureObject_ = object;

        for(const MeshMaterial& material : mesh.materials){
            loadMaterialTexture(mesh, material.albedoTexture, material.albedoPath, TextureRole::Albedo);
            loadMaterialTexture(mesh, material.normalTexture, material.normalPath, TextureRole::Normal);
            loadMaterialTexture(mesh, material.ormTexture, material.ormPath, TextureRole::Orm);
        }

        currentTextureObject_ = previousTextureObject;
    }

    for(BasicObject* child : object->const_children){
        loadTexturesRecursive(child);
    }

    for(BasicObject* child : object->dynamic_children){
        loadTexturesRecursive(child);
    }
}

uint32_t Engine::Impl::loadTexture(const std::string& path, TextureRole role){
    if(path.empty()){
        return 0;
    }

    const auto& indices =
        role == TextureRole::Albedo ? albedoTextureIndices_ :
        role == TextureRole::Normal ? normalTextureIndices_ :
        ormTextureIndices_;
    const auto existing = indices.find(path);

    if(existing != indices.end()){
        return existing->second;
    }

    std::filesystem::path resolved = std::filesystem::u8path(path);

    if(!std::filesystem::is_regular_file(resolved)){
        if(resolved.is_absolute()){
            std::fprintf(stderr, "[engine] texture not found: %s\n", path.c_str());
            return 0;
        }

        std::filesystem::path directory = std::filesystem::current_path();
        bool found = false;

        for(int depth = 0; depth < 6; ++depth){
            const std::filesystem::path direct = directory / resolved;

            if(std::filesystem::is_regular_file(direct)){
                resolved = direct;
                found = true;
                break;
            }

            const std::filesystem::path asset = directory / "assets" / "textures" / resolved;

            if(std::filesystem::is_regular_file(asset)){
                resolved = asset;
                found = true;
                break;
            }

            if(!directory.has_parent_path()){
                break;
            }

            directory = directory.parent_path();
        }

        if(!found){
            std::fprintf(stderr, "[engine] texture not found: %s\n", path.c_str());
            return 0;
        }
    }

    std::ifstream file(resolved, std::ios::binary);

    if(!file){
        std::fprintf(stderr, "[engine] failed to open texture: %s\n", path.c_str());
        return 0;
    }

    const std::vector<char> encoded{
        std::istreambuf_iterator<char>(file),
        std::istreambuf_iterator<char>()
    };

    return loadTextureData(
        reinterpret_cast<const uint8_t*>(encoded.data()),
        encoded.size(),
        path,
        role
    );
}

uint32_t Engine::Impl::loadTextureData(
    const uint8_t* data,
    size_t size,
    const std::string& key,
    TextureRole role
){
    if(data == nullptr || size == 0){
        return 0;
    }

    const auto& indices =
        role == TextureRole::Albedo ? albedoTextureIndices_ :
        role == TextureRole::Normal ? normalTextureIndices_ :
        ormTextureIndices_;
    const auto existing = indices.find(key);

    if(existing != indices.end()){
        return existing->second;
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(
        data,
        static_cast<int>(size),
        &width,
        &height,
        &channels,
        4
    );

    if(pixels == nullptr){
        std::fprintf(stderr, "[engine] failed to decode texture: %s\n", key.c_str());
        return 0;
    }

    const uint32_t textureIndex = uploadTexturePixels(
        reinterpret_cast<const uint8_t*>(pixels),
        width,
        height,
        key,
        role
    );

    stbi_image_free(pixels);
    return textureIndex;
}

uint32_t Engine::Impl::loadMaterialTexture(
    const Mesh& mesh,
    int textureIndex,
    const std::string& path,
    TextureRole role
){
    if(textureIndex >= 0 && static_cast<size_t>(textureIndex) < mesh.textures.size()){
        const MeshTexture& texture = mesh.textures[static_cast<size_t>(textureIndex)];

        if(texture.encoded != nullptr && !texture.encoded->empty()){
            const std::string key = texture.key.empty()
                ? "@egm/texture/" + std::to_string(textureIndex)
                : texture.key;

            return loadTextureData(texture.encoded->data(), texture.encoded->size(), key, role);
        }
    }

    if(!path.empty()){
        return loadTexture(path, role);
    }

    return 0;
}

uint32_t Engine::Impl::resolveTextureIndex(
    const Mesh& mesh,
    int textureIndex,
    const std::string& path,
    TextureRole role
) const{
    const auto& indices =
        role == TextureRole::Albedo ? albedoTextureIndices_ :
        role == TextureRole::Normal ? normalTextureIndices_ :
        ormTextureIndices_;

    if(textureIndex >= 0 && static_cast<size_t>(textureIndex) < mesh.textures.size()){
        const auto found = indices.find(mesh.textures[static_cast<size_t>(textureIndex)].key);

        if(found != indices.end()){
            return found->second;
        }
    }

    if(!path.empty()){
        const auto found = indices.find(path);

        if(found != indices.end()){
            return found->second;
        }
    }

    return 0;
}

uint32_t Engine::Impl::uploadTexturePixels(
    const uint8_t* pixels,
    int width,
    int height,
    const std::string& key,
    TextureRole role
){
    if(pixels == nullptr || width <= 0 || height <= 0){
        return 0;
    }

    auto& textures =
        role == TextureRole::Albedo ? albedoTextures_ :
        role == TextureRole::Normal ? normalTextures_ :
        ormTextures_;
    auto& indices =
        role == TextureRole::Albedo ? albedoTextureIndices_ :
        role == TextureRole::Normal ? normalTextureIndices_ :
        ormTextureIndices_;

    if(textures.size() >= kMaxTextures){
        if(!textureLimitWarning_){
            textureLimitWarning_ = true;
            std::fprintf(
                stderr,
                "[engine] warning: material texture limit reached (%u per type); "
                "using the fallback texture for extra textures\n",
                kMaxTextures
            );
        }
        if(!key.empty()){
            indices[key] = 0;
        }
        if(currentTextureObject_ != nullptr &&
           std::find(
               textureLimitObjects_.begin(),
               textureLimitObjects_.end(),
               currentTextureObject_
           ) == textureLimitObjects_.end()){
            textureLimitObjects_.push_back(currentTextureObject_);
        }
        return 0;
    }

    const VkFormat format = role == TextureRole::Albedo
        ? VK_FORMAT_R8G8B8A8_SRGB
        : VK_FORMAT_R8G8B8A8_UNORM;

    const VkDeviceSize imageSize =
        static_cast<VkDeviceSize>(width) * static_cast<VkDeviceSize>(height) * 4;

    std::vector<std::vector<uint8_t>> mipData;
    std::vector<uint32_t> mipWidths;
    std::vector<uint32_t> mipHeights;

    mipData.emplace_back(pixels, pixels + static_cast<size_t>(imageSize));
    mipWidths.push_back(static_cast<uint32_t>(width));
    mipHeights.push_back(static_cast<uint32_t>(height));

    int mipWidth = width;
    int mipHeight = height;

    while(mipWidth > 1 || mipHeight > 1){
        const int nextWidth = std::max(1, mipWidth / 2);
        const int nextHeight = std::max(1, mipHeight / 2);
        std::vector<uint8_t> next(static_cast<size_t>(nextWidth) * nextHeight * 4);

        for(int y = 0; y < nextHeight; ++y){
            for(int x = 0; x < nextWidth; ++x){
                for(int channel = 0; channel < 4; ++channel){
                    int sum = 0;
                    int count = 0;

                    for(int oy = 0; oy < 2; ++oy){
                        for(int ox = 0; ox < 2; ++ox){
                            const int sourceX = std::min(mipWidth - 1, x * 2 + ox);
                            const int sourceY = std::min(mipHeight - 1, y * 2 + oy);
                            const size_t sourceIndex =
                                (static_cast<size_t>(sourceY) * mipWidth + sourceX) * 4 + channel;
                            sum += mipData.back()[sourceIndex];
                            ++count;
                        }
                    }

                    next[(static_cast<size_t>(y) * nextWidth + x) * 4 + channel] =
                        static_cast<uint8_t>(sum / count);
                }
            }
        }

        mipData.push_back(std::move(next));
        mipWidths.push_back(static_cast<uint32_t>(nextWidth));
        mipHeights.push_back(static_cast<uint32_t>(nextHeight));
        mipWidth = nextWidth;
        mipHeight = nextHeight;
    }

    const uint32_t mipLevels = static_cast<uint32_t>(mipData.size());
    std::vector<VkDeviceSize> mipOffsets(mipLevels, 0);
    VkDeviceSize totalSize = 0;

    for(uint32_t level = 0; level < mipLevels; ++level){
        mipOffsets[level] = totalSize;
        totalSize += static_cast<VkDeviceSize>(
            mipWidths[level]
        ) * static_cast<VkDeviceSize>(
            mipHeights[level]
        ) * 4;
    }

    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    createBuffer(
        totalSize,
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        stagingBuffer,
        stagingMemory
    );

    void* mapped = nullptr;
    checkVk(vkMapMemory(device_, stagingMemory, 0, totalSize, 0, &mapped), "vkMapMemory");
    uint8_t* destination = static_cast<uint8_t*>(mapped);

    for(uint32_t level = 0; level < mipLevels; ++level){
        std::memcpy(destination + mipOffsets[level], mipData[level].data(), mipData[level].size());
    }

    vkUnmapMemory(device_, stagingMemory);

    GpuTexture texture{};
    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = format;
    imageInfo.extent.width = static_cast<uint32_t>(width);
    imageInfo.extent.height = static_cast<uint32_t>(height);
    imageInfo.extent.depth = 1;
    imageInfo.mipLevels = mipLevels;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    checkVk(vkCreateImage(device_, &imageInfo, nullptr, &texture.image), "vkCreateImage");

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, texture.image, &requirements);

    VkMemoryAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = findMemoryType(
        requirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
    );

    checkVk(vkAllocateMemory(device_, &allocateInfo, nullptr, &texture.memory), "vkAllocateMemory");
    checkVk(vkBindImageMemory(device_, texture.image, texture.memory, 0), "vkBindImageMemory");

    transitionImageLayout(
        texture.image,
        format,
        VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        0,
        mipLevels
    );

    std::vector<VkBufferImageCopy> regions;

    for(uint32_t level = 0; level < mipLevels; ++level){
        VkBufferImageCopy region{};
        region.bufferOffset = mipOffsets[level];
        region.bufferRowLength = 0;
        region.bufferImageHeight = 0;
        region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        region.imageSubresource.mipLevel = level;
        region.imageSubresource.baseArrayLayer = 0;
        region.imageSubresource.layerCount = 1;
        region.imageOffset = {0, 0, 0};
        region.imageExtent = {mipWidths[level], mipHeights[level], 1};
        regions.push_back(region);
    }

    copyBufferToImage(stagingBuffer, texture.image, regions);

    transitionImageLayout(
        texture.image,
        format,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        0,
        mipLevels
    );

    vkDestroyBuffer(device_, stagingBuffer, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = texture.image;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = mipLevels;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;

    checkVk(vkCreateImageView(device_, &viewInfo, nullptr, &texture.view), "vkCreateImageView");

    const uint32_t textureIndex = static_cast<uint32_t>(textures.size());
    textures.push_back(texture);

    if(!key.empty()){
        indices[key] = textureIndex;
    }

    return textureIndex;
}

VkDescriptorSet Engine::Impl::createUiTextureDescriptor(
    VkImageView view,
    bool nearest
){
    if(view == VK_NULL_HANDLE || uiTexturePool_ == VK_NULL_HANDLE ||
       uiTextureSetLayout_ == VK_NULL_HANDLE){
        return VK_NULL_HANDLE;
    }
    VkDescriptorSetAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocateInfo.descriptorPool = uiTexturePool_;
    allocateInfo.descriptorSetCount = 1;
    allocateInfo.pSetLayouts = &uiTextureSetLayout_;
    VkDescriptorSet set = VK_NULL_HANDLE;
    if(vkAllocateDescriptorSets(device_, &allocateInfo, &set) != VK_SUCCESS){
        return VK_NULL_HANDLE;
    }
    VkDescriptorImageInfo imageInfo{};
    imageInfo.sampler = nearest ? nearestTextureSampler_ : textureSampler_;
    imageInfo.imageView = view;
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    return set;
}

VkDescriptorSet Engine::Impl::uiTextureDescriptorForAlbedo(
    uint32_t textureIndex,
    bool nearest
){
    if(textureIndex >= albedoTextures_.size()){
        return uiWhiteTextureSet_;
    }
    const std::uint64_t key =
        (static_cast<std::uint64_t>(textureIndex) << 1) |
        (nearest ? 1ULL : 0ULL);
    const auto found = uiTextureSets_.find(key);
    if(found != uiTextureSets_.end()){
        const VkImageView currentView = albedoTextures_[textureIndex].view;
        const auto viewIt = uiTextureViews_.find(key);
        if(viewIt != uiTextureViews_.end() && viewIt->second == currentView){
            return found->second;
        }
        VkDescriptorImageInfo imageInfo{};
        imageInfo.sampler = nearest ? nearestTextureSampler_ : textureSampler_;
        imageInfo.imageView = currentView;
        imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = found->second;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &imageInfo;
        vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
        uiTextureViews_[key] = currentView;
        return found->second;
    }
    const VkDescriptorSet set = createUiTextureDescriptor(
        albedoTextures_[textureIndex].view,
        nearest
    );
    if(set != VK_NULL_HANDLE){
        uiTextureSets_.emplace(key, set);
        uiTextureViews_[key] = albedoTextures_[textureIndex].view;
    }
    return set != VK_NULL_HANDLE ? set : uiWhiteTextureSet_;
}

uint32_t Engine::Impl::loadUiImageTexture(const std::string& source){
    if(source.empty()){
        return 0;
    }
    const std::filesystem::path path =
        projectAssetRootPath() / "Assets" / "Images" / std::filesystem::u8path(source);
    std::error_code error;
    if(!std::filesystem::is_regular_file(path, error)){
        return 0;
    }
    std::string extension = std::filesystem::u8path(source).extension().u8string();
    std::transform(
        extension.begin(),
        extension.end(),
        extension.begin(),
        [](unsigned char value){ return static_cast<char>(std::tolower(value)); }
    );
    if(extension == ".svg"){
        const auto existing = svgTextureIndices_.find(source);
        if(existing != svgTextureIndices_.end()){
            return existing->second;
        }
        std::vector<std::uint8_t> rgba;
        int width = 0;
        int height = 0;
        std::string rasterError;
        if(!rasterizeSvgFile(
               path.u8string(),
               rgba,
               width,
               height,
               1024,
               &rasterError
           )){
            std::fprintf(
                stderr,
                "[engine] failed to rasterize SVG %s: %s\n",
                source.c_str(),
                rasterError.c_str()
            );
            return 0;
        }
        // SVG rasterization is top-down; sampled images are stored bottom-up.
        std::vector<std::uint8_t> bottomUp(rgba.size());
        const std::size_t rowBytes = static_cast<std::size_t>(width) * 4;
        for(int y = 0; y < height; ++y){
            std::memcpy(
                bottomUp.data() + static_cast<std::size_t>(y) * rowBytes,
                rgba.data() + static_cast<std::size_t>(height - 1 - y) * rowBytes,
                rowBytes
            );
        }
        const uint32_t index = uploadTexturePixels(
            bottomUp.data(),
            width,
            height,
            path.u8string(),
            TextureRole::Albedo
        );
        if(index != 0){
            svgTextureIndices_[source] = index;
        }
        return index;
    }
    return loadTexture(path.u8string(), TextureRole::Albedo);
}

Engine::Impl::GpuTexture Engine::Impl::createSampledTextureFromRgba(
    const uint8_t* pixels,
    int width,
    int height
){
    GpuTexture texture{};
    if(pixels == nullptr || width <= 0 || height <= 0){
        return texture;
    }
    const VkDeviceSize imageSize =
        static_cast<VkDeviceSize>(width) * static_cast<VkDeviceSize>(height) * 4;
    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    createBuffer(
        imageSize,
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        stagingBuffer,
        stagingMemory
    );
    void* mapped = nullptr;
    checkVk(vkMapMemory(device_, stagingMemory, 0, imageSize, 0, &mapped), "vkMapMemory");
    std::memcpy(mapped, pixels, static_cast<std::size_t>(imageSize));
    vkUnmapMemory(device_, stagingMemory);

    const VkFormat format = VK_FORMAT_R8G8B8A8_SRGB;
    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = format;
    imageInfo.extent.width = static_cast<uint32_t>(width);
    imageInfo.extent.height = static_cast<uint32_t>(height);
    imageInfo.extent.depth = 1;
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    checkVk(vkCreateImage(device_, &imageInfo, nullptr, &texture.image), "vkCreateImage(video)");

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, texture.image, &requirements);
    VkMemoryAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = findMemoryType(
        requirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
    );
    checkVk(vkAllocateMemory(device_, &allocateInfo, nullptr, &texture.memory), "vkAllocateMemory(video)");
    checkVk(vkBindImageMemory(device_, texture.image, texture.memory, 0), "vkBindImageMemory(video)");

    transitionImageLayout(
        texture.image,
        format,
        VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
    );
    VkBufferImageCopy region{};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent = {
        static_cast<uint32_t>(width),
        static_cast<uint32_t>(height),
        1
    };
    copyBufferToImage(stagingBuffer, texture.image, {region});
    transitionImageLayout(
        texture.image,
        format,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
    );
    vkDestroyBuffer(device_, stagingBuffer, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = texture.image;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.layerCount = 1;
    checkVk(vkCreateImageView(device_, &viewInfo, nullptr, &texture.view), "vkCreateImageView(video)");
    return texture;
}

void Engine::Impl::destroyGpuTexture(GpuTexture& texture){
    if(texture.view != VK_NULL_HANDLE){
        vkDestroyImageView(device_, texture.view, nullptr);
        texture.view = VK_NULL_HANDLE;
    }
    if(texture.image != VK_NULL_HANDLE){
        vkDestroyImage(device_, texture.image, nullptr);
        texture.image = VK_NULL_HANDLE;
    }
    if(texture.memory != VK_NULL_HANDLE){
        vkFreeMemory(device_, texture.memory, nullptr);
        texture.memory = VK_NULL_HANDLE;
    }
}

VkDescriptorSet Engine::Impl::updateVideoTexture(VideoProp* video){
    if(video == nullptr){
        return VK_NULL_HANDLE;
    }
    VideoTextureState& state = videoTextures_[video];
    std::vector<uint8_t> rgba;
    int width = 0;
    int height = 0;
    if(video->consumeFrame(rgba, width, height) &&
       width > 0 && height > 0 &&
       rgba.size() >= static_cast<std::size_t>(width) * height * 4){
        // Convert the decoder's top-down RGBA into the bottom-up row order
        // used by the other sampled images in the engine.
        std::vector<uint8_t> bottomUp(rgba.size());
        const std::size_t rowBytes = static_cast<std::size_t>(width) * 4;
        for(int y = 0; y < height; ++y){
            std::memcpy(
                bottomUp.data() + static_cast<std::size_t>(y) * rowBytes,
                rgba.data() + static_cast<std::size_t>(height - 1 - y) * rowBytes,
                rowBytes
            );
        }
        GpuTexture texture = createSampledTextureFromRgba(
            bottomUp.data(), width, height
        );
        if(texture.view != VK_NULL_HANDLE){
            vkQueueWaitIdle(graphicsQueue_);
            destroyGpuTexture(state.texture);
            state.texture = texture;
        }
    }
    if(state.texture.view == VK_NULL_HANDLE){
        return VK_NULL_HANDLE;
    }
    if(state.descriptorSet == VK_NULL_HANDLE){
        state.descriptorSet = createUiTextureDescriptor(
            state.texture.view, false
        );
    }else{
        VkDescriptorImageInfo imageInfo{};
        imageInfo.sampler = textureSampler_;
        imageInfo.imageView = state.texture.view;
        imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = state.descriptorSet;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &imageInfo;
        vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    }
    return state.descriptorSet;
}

void Engine::Impl::buildParticle3DBatches(){
    particle3DBatches_.clear();
    std::vector<Particle3DVertex> vertices;

    const auto appendTextQuad = [&](
        const glm::mat4& worldMatrix,
        bool billboard,
        float left,
        float top,
        float width,
        float height,
        const glm::vec4& color
    ){
        const float right = left + width;
        const float bottom = top - height;
        // Billboard ignores rotation and uses the object's position/scale.
        const glm::vec3 origin = glm::vec3(worldMatrix[3]);
        const float scale = billboard
            ? std::max(
                glm::length(glm::vec3(worldMatrix[0])),
                std::max(
                    glm::length(glm::vec3(worldMatrix[1])),
                    glm::length(glm::vec3(worldMatrix[2]))
                )
            )
            : 1.0f;
        const auto makeVertex = [&](float x, float y, float u, float v){
            Particle3DVertex vertex{};
            vertex.color = color;
            if(billboard){
                vertex.center = origin;
                vertex.corner = {x * scale, y * scale};
                vertex.size = 1.0f;
            }else{
                vertex.center = glm::vec3(
                    worldMatrix * glm::vec4(x, y, 0.0f, 1.0f)
                );
                vertex.corner = {0.0f, 0.0f};
                vertex.size = 0.0f;
            }
            vertex.uv = {u, v};
            return vertex;
        };
        const Particle3DVertex quad[6] = {
            makeVertex(left, top, 0.0f, 1.0f),
            makeVertex(right, top, 1.0f, 1.0f),
            makeVertex(right, bottom, 1.0f, 0.0f),
            makeVertex(left, top, 0.0f, 1.0f),
            makeVertex(right, bottom, 1.0f, 0.0f),
            makeVertex(left, bottom, 0.0f, 0.0f)
        };
        for(const Particle3DVertex& vertex : quad){
            vertices.push_back(vertex);
        }
    };

    const auto appendParticle = [&](
        const Vec3& worldPosition,
        double size,
        const Vec4& color
    ){
        const float halfSize = static_cast<float>(size) * 0.5f;
        const glm::vec3 center(
            static_cast<float>(worldPosition.x),
            static_cast<float>(worldPosition.y),
            static_cast<float>(worldPosition.z)
        );
        const glm::vec4 particleColor(
            static_cast<float>(color.x),
            static_cast<float>(color.y),
            static_cast<float>(color.z),
            static_cast<float>(color.w)
        );
        const Particle3DVertex corners[6] = {
            {particleColor, center, {-halfSize,  halfSize}, {0.0f, 1.0f}, static_cast<float>(size)},
            {particleColor, center, { halfSize,  halfSize}, {1.0f, 1.0f}, static_cast<float>(size)},
            {particleColor, center, { halfSize, -halfSize}, {1.0f, 0.0f}, static_cast<float>(size)},
            {particleColor, center, {-halfSize,  halfSize}, {0.0f, 1.0f}, static_cast<float>(size)},
            {particleColor, center, { halfSize, -halfSize}, {1.0f, 0.0f}, static_cast<float>(size)},
            {particleColor, center, {-halfSize, -halfSize}, {0.0f, 0.0f}, static_cast<float>(size)}
        };
        for(const Particle3DVertex& vertex : corners){
            vertices.push_back(vertex);
        }
    };

    const auto visit = [&](auto&& self, BasicObject* object, const glm::mat4& parent){
        if(object == nullptr || object->hidden){
            return;
        }
        const glm::mat4 worldMatrix = parent * toMatrix(object->transform);
        if(ParticleSystemProp* particles =
               dynamic_cast<ParticleSystemProp*>(object)){
            if(!particles->particles().empty()){
                VkDescriptorSet textureSet = uiWhiteTextureSet_;
                if(!particles->texture.empty()){
                    const uint32_t textureIndex =
                        loadUiImageTexture(particles->texture);
                    if(textureIndex != 0){
                        textureSet = uiTextureDescriptorForAlbedo(textureIndex, false);
                    }
                }
                if(textureSet != VK_NULL_HANDLE){
                    Particle3DBatch batch{};
                    batch.firstVertex = static_cast<uint32_t>(vertices.size());
                    batch.textureSet = textureSet;
                    batch.additive = particles->blendMode ==
                        ParticleSystemProp::BlendMode::Additive;
                    for(const Particle3D& particle : particles->particles()){
                        Vec3 worldPosition = particle.position;
                        double worldSize = particle.size;
                        if(!particles->simulateInWorldSpace){
                            const glm::vec4 local(
                                static_cast<float>(particle.position.x),
                                static_cast<float>(particle.position.y),
                                static_cast<float>(particle.position.z),
                                1.0f
                            );
                            const glm::vec4 transformed = worldMatrix * local;
                            worldPosition = {
                                transformed.x,
                                transformed.y,
                                transformed.z
                            };
                            const float scaleX = glm::length(glm::vec3(worldMatrix[0]));
                            const float scaleY = glm::length(glm::vec3(worldMatrix[1]));
                            const float scaleZ = glm::length(glm::vec3(worldMatrix[2]));
                            worldSize *= static_cast<double>(
                                std::max(scaleX, std::max(scaleY, scaleZ))
                            );
                        }
                        appendParticle(
                            worldPosition, worldSize, particle.color
                        );
                    }
                    batch.vertexCount =
                        static_cast<uint32_t>(vertices.size()) - batch.firstVertex;
                    if(batch.vertexCount > 0){
                        particle3DBatches_.push_back(batch);
                    }
                }
            }
        }
        if(Text3DProp* textProp = dynamic_cast<Text3DProp*>(object)){
            if(!textProp->text.empty()){
                engineg::text::TextStyle style;
                style.text = textProp->text;
                style.font = textProp->font;
                style.fontSize = textProp->fontSize;
                style.maxWidth = textProp->maxWidth;
                style.lineSpacing = textProp->lineSpacing;
                // 3D text is laid out at a fixed point size and wraps at a
                // fixed point width. Rasterize one em at 96 pixels so the
                // texture resolution does not depend on Transform scale.
                constexpr float kPixelsPerEm = 96.0f;
                constexpr float kPointsPerWorldUnit = 96.0f;
                const float pixelsPerPoint = textProp->fontSize > 0.0f
                    ? kPixelsPerEm / textProp->fontSize
                    : 1.0f;
                float blockWidth = 0.0f;
                float blockHeight = 0.0f;
                const VkDescriptorSet textureSet = ensureTextTexture(
                    style, pixelsPerPoint, blockWidth, blockHeight
                );
                if(textureSet != VK_NULL_HANDLE &&
                   blockWidth > 0.0f && blockHeight > 0.0f){
                    // blockWidth/blockHeight are in points; Transform scale
                    // turns them into the displayed size in world space.
                    const float worldWidth =
                        blockWidth / kPointsPerWorldUnit;
                    const float worldHeight =
                        blockHeight / kPointsPerWorldUnit;
                    const float left = textProp->hAlign ==
                        Text3DProp::HAlign::Center
                        ? -worldWidth * 0.5f
                        : (textProp->hAlign == Text3DProp::HAlign::Right
                            ? -worldWidth
                            : 0.0f);
                    const float top = textProp->vAlign ==
                        Text3DProp::VAlign::Middle
                        ? worldHeight * 0.5f
                        : (textProp->vAlign == Text3DProp::VAlign::Bottom
                            ? worldHeight
                            : 0.0f);
                    Particle3DBatch batch{};
                    batch.firstVertex = static_cast<uint32_t>(vertices.size());
                    batch.textureSet = textureSet;
                    batch.additive = false;
                    appendTextQuad(
                        worldMatrix,
                        textProp->billboard,
                        left,
                        top,
                        worldWidth,
                        worldHeight,
                        glm::vec4(
                            static_cast<float>(textProp->color.x),
                            static_cast<float>(textProp->color.y),
                            static_cast<float>(textProp->color.z),
                            static_cast<float>(textProp->color.w)
                        )
                    );
                    batch.vertexCount =
                        static_cast<uint32_t>(vertices.size()) - batch.firstVertex;
                    if(batch.vertexCount > 0){
                        particle3DBatches_.push_back(batch);
                    }
                }
            }
        }
        for(BasicObject* child : object->const_children){
            self(self, child, worldMatrix);
        }
        for(BasicObject* child : object->dynamic_children){
            self(self, child, worldMatrix);
        }
    };
    visit(visit, rootObject_, glm::mat4(1.0f));

    if(vertices.empty()){
        return;
    }
    const VkDeviceSize required =
        static_cast<VkDeviceSize>(vertices.size()) * sizeof(Particle3DVertex);
    ParticleVertexBuffer& buffer = particleVertexBuffers_[currentFrame_];
    if(buffer.capacity < required){
        if(buffer.buffer != VK_NULL_HANDLE){
            vkDeviceWaitIdle(device_);
            if(buffer.mapped != nullptr){
                vkUnmapMemory(device_, buffer.memory);
                buffer.mapped = nullptr;
            }
            vkDestroyBuffer(device_, buffer.buffer, nullptr);
            vkFreeMemory(device_, buffer.memory, nullptr);
            buffer = {};
        }
        createBuffer(
            required,
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            buffer.buffer,
            buffer.memory
        );
        checkVk(
            vkMapMemory(
                device_, buffer.memory, 0, required, 0, &buffer.mapped
            ),
            "vkMapMemory(3D particles)"
        );
        buffer.capacity = required;
    }
    if(buffer.mapped != nullptr){
        std::memcpy(buffer.mapped, vertices.data(), static_cast<std::size_t>(required));
    }
}

VkDescriptorSet Engine::Impl::ensureTextTexture(
    const engineg::text::TextStyle& style,
    float pixelsPerUnit,
    float& logicalWidth,
    float& logicalHeight
){
    logicalWidth = 0.0f;
    logicalHeight = 0.0f;
    if(style.text.empty() || style.fontSize <= 0.0f){
        return VK_NULL_HANDLE;
    }
    const std::string fontRoot = projectAssetRootPath().u8string();
    const std::string signature =
        style.text + '\n' + style.font + '\n' +
        std::to_string(style.fontSize) + '\n' +
        std::to_string(style.maxWidth) + '\n' +
        std::to_string(style.lineSpacing) + '\n' +
        std::to_string(pixelsPerUnit);
    TextTextureState& state = textTextureCache_[signature];
    if(state.texture.view == VK_NULL_HANDLE){
        const engineg::text::RenderedText rendered =
            engineg::text::TextRenderer::render(
                style, pixelsPerUnit, fontRoot
            );
        if(rendered.width <= 0 || rendered.height <= 0 ||
           rendered.rgba.empty()){
            return VK_NULL_HANDLE;
        }
        logicalWidth = rendered.layout.width;
        logicalHeight = rendered.layout.height;
        const std::size_t rowBytes =
            static_cast<std::size_t>(rendered.width) * 4;
        std::vector<uint8_t> bottomUp(rendered.rgba.size());
        for(int y = 0; y < rendered.height; ++y){
            std::memcpy(
                bottomUp.data() + static_cast<std::size_t>(y) * rowBytes,
                rendered.rgba.data() +
                    static_cast<std::size_t>(rendered.height - 1 - y) * rowBytes,
                rowBytes
            );
        }
        vkQueueWaitIdle(graphicsQueue_);
        state.texture = createSampledTextureFromRgba(
            bottomUp.data(), rendered.width, rendered.height
        );
        if(state.texture.view != VK_NULL_HANDLE){
            state.descriptorSet = createUiTextureDescriptor(
                state.texture.view, false
            );
        }
    }else{
        const engineg::text::TextLayout layout =
            engineg::text::TextRenderer::measure(
                style, pixelsPerUnit, fontRoot
            );
        logicalWidth = layout.width;
        logicalHeight = layout.height;
    }
    return state.descriptorSet;
}

void Engine::Impl::destroyParticle3DBuffers(){
    for(ParticleVertexBuffer& buffer : particleVertexBuffers_){
        if(buffer.mapped != nullptr){
            vkUnmapMemory(device_, buffer.memory);
            buffer.mapped = nullptr;
        }
        if(buffer.buffer != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, buffer.buffer, nullptr);
            buffer.buffer = VK_NULL_HANDLE;
        }
        if(buffer.memory != VK_NULL_HANDLE){
            vkFreeMemory(device_, buffer.memory, nullptr);
            buffer.memory = VK_NULL_HANDLE;
        }
        buffer.capacity = 0;
    }
    particle3DBatches_.clear();
}

void Engine::Impl::transitionImageLayout(
    VkImage image,
    VkFormat format,
    VkImageLayout oldLayout,
    VkImageLayout newLayout,
    uint32_t baseMipLevel,
    uint32_t mipLevelCount
){
    (void)format;

    VkCommandBufferAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocateInfo.commandPool = commandPool_;
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandBufferCount = 1;

    VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
    checkVk(vkAllocateCommandBuffers(device_, &allocateInfo, &commandBuffer), "vkAllocateCommandBuffers");

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    checkVk(vkBeginCommandBuffer(commandBuffer, &beginInfo), "vkBeginCommandBuffer");

    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = baseMipLevel;
    barrier.subresourceRange.levelCount = mipLevelCount;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;

    VkPipelineStageFlags sourceStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    VkPipelineStageFlags destinationStage = VK_PIPELINE_STAGE_TRANSFER_BIT;

    if(oldLayout == VK_IMAGE_LAYOUT_UNDEFINED &&
       newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL){
        barrier.srcAccessMask = 0;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    }else if(oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL &&
             newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL){
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        sourceStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        destinationStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    }else{
        throw std::runtime_error("Unsupported Vulkan image layout transition");
    }

    vkCmdPipelineBarrier(
        commandBuffer,
        sourceStage,
        destinationStage,
        0,
        0,
        nullptr,
        0,
        nullptr,
        1,
        &barrier
    );

    checkVk(vkEndCommandBuffer(commandBuffer), "vkEndCommandBuffer");

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer;

    checkVk(vkQueueSubmit(graphicsQueue_, 1, &submitInfo, VK_NULL_HANDLE), "vkQueueSubmit");
    checkVk(vkQueueWaitIdle(graphicsQueue_), "vkQueueWaitIdle");
    vkFreeCommandBuffers(device_, commandPool_, 1, &commandBuffer);
}

void Engine::Impl::copyBufferToImage(
    VkBuffer buffer,
    VkImage image,
    const std::vector<VkBufferImageCopy>& regions
){
    VkCommandBufferAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocateInfo.commandPool = commandPool_;
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandBufferCount = 1;

    VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
    checkVk(vkAllocateCommandBuffers(device_, &allocateInfo, &commandBuffer), "vkAllocateCommandBuffers");

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    checkVk(vkBeginCommandBuffer(commandBuffer, &beginInfo), "vkBeginCommandBuffer");

    vkCmdCopyBufferToImage(
        commandBuffer,
        buffer,
        image,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        static_cast<uint32_t>(regions.size()),
        regions.data()
    );

    checkVk(vkEndCommandBuffer(commandBuffer), "vkEndCommandBuffer");

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer;

    checkVk(vkQueueSubmit(graphicsQueue_, 1, &submitInfo, VK_NULL_HANDLE), "vkQueueSubmit");
    checkVk(vkQueueWaitIdle(graphicsQueue_), "vkQueueWaitIdle");
    vkFreeCommandBuffers(device_, commandPool_, 1, &commandBuffer);
}

void Engine::Impl::destroyTextures(bool destroySampler){
    for(std::vector<GpuTexture>* textures : {&albedoTextures_, &normalTextures_, &ormTextures_}){
        for(GpuTexture& texture : *textures){
            if(texture.view != VK_NULL_HANDLE){
                vkDestroyImageView(device_, texture.view, nullptr);
            }

            if(texture.image != VK_NULL_HANDLE){
                vkDestroyImage(device_, texture.image, nullptr);
            }

            if(texture.memory != VK_NULL_HANDLE){
                vkFreeMemory(device_, texture.memory, nullptr);
            }
        }

        textures->clear();
    }

    albedoTextureIndices_.clear();
    svgTextureIndices_.clear();
    normalTextureIndices_.clear();
    ormTextureIndices_.clear();
    if(destroySampler && textureSampler_ != VK_NULL_HANDLE){
        vkDestroySampler(device_, textureSampler_, nullptr);
        textureSampler_ = VK_NULL_HANDLE;
    }
    if(destroySampler && nearestTextureSampler_ != VK_NULL_HANDLE){
        vkDestroySampler(device_, nearestTextureSampler_, nullptr);
        nearestTextureSampler_ = VK_NULL_HANDLE;
    }
}

void Engine::Impl::destroyMeshCache(){
    for(auto& entry : meshes_){
        GpuMesh& mesh = entry.second;

        if(mesh.vertexBuffer != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, mesh.vertexBuffer, nullptr);
        }
        if(mesh.vertexMemory != VK_NULL_HANDLE){
            vkFreeMemory(device_, mesh.vertexMemory, nullptr);
        }
        if(mesh.indexBuffer != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, mesh.indexBuffer, nullptr);
        }
        if(mesh.indexMemory != VK_NULL_HANDLE){
            vkFreeMemory(device_, mesh.indexMemory, nullptr);
        }
        if(mesh.rangeBuffer != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, mesh.rangeBuffer, nullptr);
        }
        if(mesh.rangeMemory != VK_NULL_HANDLE){
            vkFreeMemory(device_, mesh.rangeMemory, nullptr);
        }
        if(mesh.influenceBuffer != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, mesh.influenceBuffer, nullptr);
        }
        if(mesh.influenceMemory != VK_NULL_HANDLE){
            vkFreeMemory(device_, mesh.influenceMemory, nullptr);
        }
    }
    meshes_.clear();
}

void Engine::Impl::updateTextureDescriptors(){
    if(descriptorSets_.empty() ||
       albedoTextures_.empty() ||
       normalTextures_.empty() ||
       ormTextures_.empty()){
        return;
    }

    for(uint32_t frame = 0; frame < descriptorSets_.size(); ++frame){
        std::array<VkDescriptorImageInfo, kMaxTextures> albedoInfos{};
        std::array<VkDescriptorImageInfo, kMaxTextures> normalInfos{};
        std::array<VkDescriptorImageInfo, kMaxTextures> ormInfos{};
        VkDescriptorImageInfo samplerInfo{};
        samplerInfo.sampler = textureSampler_;

        for(uint32_t textureIndex = 0; textureIndex < kMaxTextures; ++textureIndex){
            const GpuTexture& albedo = albedoTextures_[
                textureIndex < albedoTextures_.size() ? textureIndex : 0
            ];
            const GpuTexture& normal = normalTextures_[
                textureIndex < normalTextures_.size() ? textureIndex : 0
            ];
            const GpuTexture& orm = ormTextures_[
                textureIndex < ormTextures_.size() ? textureIndex : 0
            ];

            albedoInfos[textureIndex].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            albedoInfos[textureIndex].imageView = albedo.view;
            albedoInfos[textureIndex].sampler = VK_NULL_HANDLE;

            normalInfos[textureIndex].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            normalInfos[textureIndex].imageView = normal.view;
            normalInfos[textureIndex].sampler = VK_NULL_HANDLE;

            ormInfos[textureIndex].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            ormInfos[textureIndex].imageView = orm.view;
            ormInfos[textureIndex].sampler = VK_NULL_HANDLE;
        }

        VkWriteDescriptorSet writes[4]{};
        for(uint32_t writeIndex = 0; writeIndex < 3; ++writeIndex){
            writes[writeIndex].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[writeIndex].dstSet = descriptorSets_[frame];
            writes[writeIndex].dstBinding = 2 + writeIndex;
            writes[writeIndex].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            writes[writeIndex].descriptorCount = kMaxTextures;
        }
        writes[0].pImageInfo = albedoInfos.data();
        writes[1].pImageInfo = normalInfos.data();
        writes[2].pImageInfo = ormInfos.data();
        writes[3].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[3].dstSet = descriptorSets_[frame];
        writes[3].dstBinding = 5;
        writes[3].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        writes[3].descriptorCount = 1;
        writes[3].pImageInfo = &samplerInfo;
        vkUpdateDescriptorSets(device_, 4, writes, 0, nullptr);
    }
}

void Engine::Impl::reloadSceneAssets(){
    restartAudio();
    if(device_ == VK_NULL_HANDLE){
        return;
    }

    vkDeviceWaitIdle(device_);
    destroyImageGraphPlanResources();
    destroyMeshCache();
    destroySkinResources();
    animationRuntime_.clear();

    // Keep textureSampler_ alive: the OIT/UI/ImGui descriptor sets hold it.
    destroyTextures(false);
    loadTextures(rootObject_);
    updateTextureDescriptors();
    if(uiWhiteTextureSet_ != VK_NULL_HANDLE && !albedoTextures_.empty()){
        VkDescriptorImageInfo imageInfo{};
        imageInfo.sampler = textureSampler_;
        imageInfo.imageView = albedoTextures_[0].view;
        imageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = uiWhiteTextureSet_;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &imageInfo;
        vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    }
}

std::filesystem::path Engine::Impl::projectAssetRootPath() const{
    if(!imageAssetRoot_.empty()){
        return std::filesystem::u8path(imageAssetRoot_);
    }
    return std::filesystem::current_path();
}

std::filesystem::path Engine::Impl::skyboxAssetRootPath() const{
    return projectAssetRootPath() / "Assets" / "Skyboxes";
}

std::string Engine::Impl::skyboxResourceKey(
    SkyboxMode mode,
    const std::string& relativePath
) const{
    const char* modeName = "solidColor";
    if(mode == SkyboxMode::Cubemap){
        modeName = "cubemap";
    }else if(mode == SkyboxMode::Shader){
        modeName = "shader";
    }
    return std::string(modeName) + "|" + relativePath;
}

bool Engine::Impl::safeRelativeAssetPath(const std::string& value) const{
    if(value.empty() || value.find('\0') != std::string::npos){
        return false;
    }
    std::filesystem::path path;
    try{
        path = std::filesystem::u8path(value);
    }catch(const std::filesystem::filesystem_error&){
        return false;
    }
    if(path.is_absolute() ||
       path.has_root_name() ||
       path.has_root_directory()){
        return false;
    }
    for(const std::filesystem::path& component : path){
        if(component == std::filesystem::path("..")){
            return false;
        }
    }
    return true;
}

bool Engine::Impl::resolveSkyboxJsonPath(
    SkyboxMode mode,
    const std::string& relativePath,
    std::filesystem::path& jsonPath,
    std::string& key
) const{
    jsonPath.clear();
    key.clear();
    if(!safeRelativeAssetPath(relativePath)){
        return false;
    }
    const std::filesystem::path root = skyboxAssetRootPath();
    const std::filesystem::path candidate = (
        root / std::filesystem::u8path(relativePath)
    ).lexically_normal();
    const std::filesystem::path absoluteRoot =
        std::filesystem::absolute(root).lexically_normal();
    const std::filesystem::path absoluteCandidate =
        std::filesystem::absolute(candidate).lexically_normal();
    const std::filesystem::path relativeToRoot =
        absoluteCandidate.lexically_relative(absoluteRoot);
    if(relativeToRoot.empty() ||
       *relativeToRoot.begin() == std::filesystem::path("..")){
        return false;
    }
    if(absoluteCandidate.extension() != std::filesystem::path(".json")){
        return false;
    }
    jsonPath = absoluteCandidate;
    key = skyboxResourceKey(
        mode,
        absoluteCandidate.generic_u8string()
    );
    return true;
}

Engine::Impl::GpuTexture Engine::Impl::createSkyboxTextureFromPixels(
    const uint8_t* pixels,
    int width,
    int height
){
    GpuTexture texture{};
    if(pixels == nullptr || width <= 0 || height <= 0){
        return texture;
    }

    const VkFormat format = VK_FORMAT_R8G8B8A8_SRGB;
    const VkDeviceSize imageSize =
        static_cast<VkDeviceSize>(width) *
        static_cast<VkDeviceSize>(height) * 4;

    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    createBuffer(
        imageSize,
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        stagingBuffer,
        stagingMemory
    );

    void* mapped = nullptr;
    checkVk(
        vkMapMemory(
            device_,
            stagingMemory,
            0,
            imageSize,
            0,
            &mapped
        ),
        "vkMapMemory(skybox)"
    );
    std::memcpy(mapped, pixels, static_cast<size_t>(imageSize));
    vkUnmapMemory(device_, stagingMemory);

    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = format;
    imageInfo.extent.width = static_cast<uint32_t>(width);
    imageInfo.extent.height = static_cast<uint32_t>(height);
    imageInfo.extent.depth = 1;
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage =
        VK_IMAGE_USAGE_TRANSFER_DST_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    checkVk(
        vkCreateImage(device_, &imageInfo, nullptr, &texture.image),
        "vkCreateImage(skybox)"
    );

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, texture.image, &requirements);
    VkMemoryAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = findMemoryType(
        requirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
    );
    checkVk(
        vkAllocateMemory(
            device_,
            &allocateInfo,
            nullptr,
            &texture.memory
        ),
        "vkAllocateMemory(skybox)"
    );
    checkVk(
        vkBindImageMemory(
            device_,
            texture.image,
            texture.memory,
            0
        ),
        "vkBindImageMemory(skybox)"
    );

    transitionImageLayout(
        texture.image,
        format,
        VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        0,
        1
    );

    VkBufferImageCopy region{};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.mipLevel = 0;
    region.imageSubresource.baseArrayLayer = 0;
    region.imageSubresource.layerCount = 1;
    region.imageExtent = {
        static_cast<uint32_t>(width),
        static_cast<uint32_t>(height),
        1
    };
    const std::vector<VkBufferImageCopy> regions{region};
    copyBufferToImage(stagingBuffer, texture.image, regions);

    transitionImageLayout(
        texture.image,
        format,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        0,
        1
    );

    vkDestroyBuffer(device_, stagingBuffer, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = texture.image;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;
    checkVk(
        vkCreateImageView(
            device_,
            &viewInfo,
            nullptr,
            &texture.view
        ),
        "vkCreateImageView(skybox)"
    );

    return texture;
}

Engine::Impl::GpuTexture Engine::Impl::createSkyboxRenderTargetTexture(
    uint32_t width,
    uint32_t height
){
    GpuTexture texture{};
    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = swapchainFormat_;
    imageInfo.extent = {width, height, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT |
        VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    checkVk(
        vkCreateImage(device_, &imageInfo, nullptr, &texture.image),
        "vkCreateImage(skybox render target)"
    );

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, texture.image, &requirements);
    VkMemoryAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = findMemoryType(
        requirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
    );
    checkVk(
        vkAllocateMemory(
            device_,
            &allocateInfo,
            nullptr,
            &texture.memory
        ),
        "vkAllocateMemory(skybox render target)"
    );
    checkVk(
        vkBindImageMemory(
            device_,
            texture.image,
            texture.memory,
            0
        ),
        "vkBindImageMemory(skybox render target)"
    );

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = texture.image;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = swapchainFormat_;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;
    checkVk(
        vkCreateImageView(
            device_,
            &viewInfo,
            nullptr,
            &texture.view
        ),
        "vkCreateImageView(skybox render target)"
    );
    return texture;
}

VkPipeline Engine::Impl::createSkyboxGraphicsPipeline(
    VkRenderPass renderPass,
    VkPipelineLayout layout,
    const std::vector<uint32_t>& vertexCode,
    const std::vector<uint32_t>& fragmentCode,
    bool blend
){
    const VkShaderModule vertexShader = createShaderModule(
        vertexCode.data(),
        vertexCode.size()
    );
    const VkShaderModule fragmentShader = createShaderModule(
        fragmentCode.data(),
        fragmentCode.size()
    );

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType =
        VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexShader;
    stages[0].pName = "main";
    stages[1].sType =
        VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentShader;
    stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType =
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType =
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType =
        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType =
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType =
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType =
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_FALSE;
    depthStencil.depthWriteEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.blendEnable = blend ? VK_TRUE : VK_FALSE;
    if(blend){
        blendAttachment.srcColorBlendFactor =
            VK_BLEND_FACTOR_SRC_ALPHA;
        blendAttachment.dstColorBlendFactor =
            VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
        blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blendAttachment.dstAlphaBlendFactor =
            VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    blendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType =
        VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.attachmentCount = 1;
    colorBlending.pAttachments = &blendAttachment;

    const VkDynamicState dynamicStates[] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR
    };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType =
        VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType =
        VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = stages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterization;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &colorBlending;
    pipelineInfo.pDynamicState = &dynamicState;
    pipelineInfo.layout = layout;
    pipelineInfo.renderPass = renderPass;
    pipelineInfo.subpass = 0;

    VkPipeline pipeline = VK_NULL_HANDLE;
    const VkResult result = vkCreateGraphicsPipelines(
        device_,
        VK_NULL_HANDLE,
        1,
        &pipelineInfo,
        nullptr,
        &pipeline
    );
    vkDestroyShaderModule(device_, vertexShader, nullptr);
    vkDestroyShaderModule(device_, fragmentShader, nullptr);
    checkVk(result, "vkCreateGraphicsPipelines(skybox)");
    return pipeline;
}

void Engine::Impl::createSkyboxPipelines(){
    if(skyboxNoImageLayout_ != VK_NULL_HANDLE ||
       renderPass_ == VK_NULL_HANDLE){
        return;
    }

    VkDescriptorSetLayoutBinding bindings[6]{};
    for(uint32_t binding = 0; binding < 6; ++binding){
        bindings[binding].binding = binding;
        bindings[binding].descriptorType =
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[binding].descriptorCount = 1;
        bindings[binding].stageFlags =
            VK_SHADER_STAGE_FRAGMENT_BIT |
            VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType =
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = 6;
    layoutInfo.pBindings = bindings;
    checkVk(
        vkCreateDescriptorSetLayout(
            device_,
            &layoutInfo,
            nullptr,
            &skyboxCubemapSetLayout_
        ),
        "vkCreateDescriptorSetLayout(skybox)"
    );

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = 6 * 256;
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = 256;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    checkVk(
        vkCreateDescriptorPool(
            device_,
            &poolInfo,
            nullptr,
            &skyboxDescriptorPool_
        ),
        "vkCreateDescriptorPool(skybox)"
    );

    VkPushConstantRange pushRange{};
    pushRange.stageFlags =
        VK_SHADER_STAGE_VERTEX_BIT |
        VK_SHADER_STAGE_FRAGMENT_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(SkyboxPushConstants);

    VkPipelineLayoutCreateInfo noImageLayoutInfo{};
    noImageLayoutInfo.sType =
        VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    noImageLayoutInfo.pushConstantRangeCount = 1;
    noImageLayoutInfo.pPushConstantRanges = &pushRange;
    checkVk(
        vkCreatePipelineLayout(
            device_,
            &noImageLayoutInfo,
            nullptr,
            &skyboxNoImageLayout_
        ),
        "vkCreatePipelineLayout(skybox no image)"
    );

    VkPipelineLayoutCreateInfo cubemapLayoutInfo{};
    cubemapLayoutInfo.sType =
        VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    cubemapLayoutInfo.setLayoutCount = 1;
    cubemapLayoutInfo.pSetLayouts = &skyboxCubemapSetLayout_;
    cubemapLayoutInfo.pushConstantRangeCount = 1;
    cubemapLayoutInfo.pPushConstantRanges = &pushRange;
    checkVk(
        vkCreatePipelineLayout(
            device_,
            &cubemapLayoutInfo,
            nullptr,
            &skyboxCubemapLayout_
        ),
        "vkCreatePipelineLayout(skybox cubemap)"
    );

    const uint8_t transparentPixel[4] = {0, 0, 0, 0};
    skyboxFallbackTexture_ = createSkyboxTextureFromPixels(
        transparentPixel,
        1,
        1
    );

    if(skyboxFallbackTexture_.view != VK_NULL_HANDLE &&
       skyboxFallbackTexture_.image != VK_NULL_HANDLE){
        VkDescriptorSetAllocateInfo fallbackAllocateInfo{};
        fallbackAllocateInfo.sType =
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        fallbackAllocateInfo.descriptorPool = skyboxDescriptorPool_;
        fallbackAllocateInfo.descriptorSetCount = 1;
        fallbackAllocateInfo.pSetLayouts = &skyboxCubemapSetLayout_;
        checkVk(
            vkAllocateDescriptorSets(
                device_,
                &fallbackAllocateInfo,
                &skyboxFallbackEnvSet_
            ),
            "vkAllocateDescriptorSets(skybox environment)"
        );

        std::array<VkDescriptorImageInfo, 6> imageInfos{};
        for(VkDescriptorImageInfo& imageInfo : imageInfos){
            imageInfo.sampler = textureSampler_;
            imageInfo.imageView = skyboxFallbackTexture_.view;
            imageInfo.imageLayout =
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = skyboxFallbackEnvSet_;
        write.dstBinding = 0;
        write.descriptorCount = 6;
        write.descriptorType =
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = imageInfos.data();
        vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
    }

    if(imageToolRenderPass_ != VK_NULL_HANDLE){
        for(uint32_t faceIndex = 0; faceIndex < 6; ++faceIndex){
            skyboxEnvBakeFaces_[faceIndex] =
                createSkyboxRenderTargetTexture(
                    kSkyboxEnvironmentSize,
                    kSkyboxEnvironmentSize
                );
            VkFramebufferCreateInfo framebufferInfo{};
            framebufferInfo.sType =
                VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
            framebufferInfo.renderPass = imageToolRenderPass_;
            framebufferInfo.attachmentCount = 1;
            framebufferInfo.pAttachments =
                &skyboxEnvBakeFaces_[faceIndex].view;
            framebufferInfo.width = kSkyboxEnvironmentSize;
            framebufferInfo.height = kSkyboxEnvironmentSize;
            framebufferInfo.layers = 1;
            checkVk(
                vkCreateFramebuffer(
                    device_,
                    &framebufferInfo,
                    nullptr,
                    &skyboxEnvBakeFramebuffers_[faceIndex]
                ),
                "vkCreateFramebuffer(skybox environment)"
            );
        }

        VkDescriptorSetAllocateInfo bakedAllocateInfo{};
        bakedAllocateInfo.sType =
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        bakedAllocateInfo.descriptorPool = skyboxDescriptorPool_;
        bakedAllocateInfo.descriptorSetCount = 1;
        bakedAllocateInfo.pSetLayouts = &skyboxCubemapSetLayout_;
        checkVk(
            vkAllocateDescriptorSets(
                device_,
                &bakedAllocateInfo,
                &skyboxBakedEnvSet_
            ),
            "vkAllocateDescriptorSets(skybox baked environment)"
        );

        std::array<VkDescriptorImageInfo, 6> bakedInfos{};
        for(uint32_t faceIndex = 0; faceIndex < 6; ++faceIndex){
            bakedInfos[faceIndex].sampler = textureSampler_;
            bakedInfos[faceIndex].imageView =
                skyboxEnvBakeFaces_[faceIndex].view;
            bakedInfos[faceIndex].imageLayout =
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        VkWriteDescriptorSet bakedWrite{};
        bakedWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        bakedWrite.dstSet = skyboxBakedEnvSet_;
        bakedWrite.dstBinding = 0;
        bakedWrite.descriptorCount = 6;
        bakedWrite.descriptorType =
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bakedWrite.pImageInfo = bakedInfos.data();
        vkUpdateDescriptorSets(device_, 1, &bakedWrite, 0, nullptr);
    }

    try{
        const std::filesystem::path shaderDirectory =
            findShaderDirectory();
        const std::vector<uint32_t> vertexCode = readSpirv(
            shaderDirectory / "skybox.vert.spv"
        );
        const std::vector<uint32_t> solidCode = readSpirv(
            shaderDirectory / "skybox_solid.frag.spv"
        );
        const std::vector<uint32_t> cubemapCode = readSpirv(
            shaderDirectory / "skybox_cubemap.frag.spv"
        );
        skyboxSolidPipeline_ = createSkyboxGraphicsPipeline(
            renderPass_,
            skyboxNoImageLayout_,
            vertexCode,
            solidCode,
            true
        );
        skyboxCubemapPipeline_ = createSkyboxGraphicsPipeline(
            renderPass_,
            skyboxCubemapLayout_,
            vertexCode,
            cubemapCode,
            true
        );
        skyboxCubemapNoBlendPipeline_ = createSkyboxGraphicsPipeline(
            renderPass_,
            skyboxCubemapLayout_,
            vertexCode,
            cubemapCode,
            false
        );
        if(imageToolRenderPass_ != VK_NULL_HANDLE){
            skyboxCubemapLayerPipeline_ =
                createSkyboxGraphicsPipeline(
                    imageToolRenderPass_,
                    skyboxCubemapLayout_,
                    vertexCode,
                    cubemapCode,
                    false
                );
        }
    }catch(const std::exception& error){
        std::fprintf(
            stderr,
            "[engine] skybox shaders unavailable: %s\n",
            error.what()
        );
    }
}

void Engine::Impl::destroySkyboxResources(){
    if(device_ == VK_NULL_HANDLE){
        skyboxResources_.clear();
        return;
    }
    for(auto& entry : skyboxResources_){
        GpuSkyboxResource& resource = entry.second;
        if(resource.shaderPipeline != VK_NULL_HANDLE){
            vkDestroyPipeline(
                device_,
                resource.shaderPipeline,
                nullptr
            );
            resource.shaderPipeline = VK_NULL_HANDLE;
        }
        if(resource.shaderNoBlendPipeline != VK_NULL_HANDLE){
            vkDestroyPipeline(
                device_,
                resource.shaderNoBlendPipeline,
                nullptr
            );
            resource.shaderNoBlendPipeline = VK_NULL_HANDLE;
        }
        if(resource.shaderLayerPipeline != VK_NULL_HANDLE){
            vkDestroyPipeline(
                device_,
                resource.shaderLayerPipeline,
                nullptr
            );
            resource.shaderLayerPipeline = VK_NULL_HANDLE;
        }
        for(GpuTexture& face : resource.faces){
            if(face.view != VK_NULL_HANDLE){
                vkDestroyImageView(device_, face.view, nullptr);
                face.view = VK_NULL_HANDLE;
            }
            if(face.image != VK_NULL_HANDLE){
                vkDestroyImage(device_, face.image, nullptr);
                face.image = VK_NULL_HANDLE;
            }
            if(face.memory != VK_NULL_HANDLE){
                vkFreeMemory(device_, face.memory, nullptr);
                face.memory = VK_NULL_HANDLE;
            }
        }
    }
    skyboxResources_.clear();
    warnedSkyboxes_.clear();
}

void Engine::Impl::destroySkyboxPipelines(){
    if(device_ == VK_NULL_HANDLE){
        return;
    }
    if(skyboxSolidPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, skyboxSolidPipeline_, nullptr);
        skyboxSolidPipeline_ = VK_NULL_HANDLE;
    }
    if(skyboxCubemapPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, skyboxCubemapPipeline_, nullptr);
        skyboxCubemapPipeline_ = VK_NULL_HANDLE;
    }
    if(skyboxCubemapNoBlendPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(
            device_,
            skyboxCubemapNoBlendPipeline_,
            nullptr
        );
        skyboxCubemapNoBlendPipeline_ = VK_NULL_HANDLE;
    }
    if(skyboxCubemapLayerPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(
            device_,
            skyboxCubemapLayerPipeline_,
            nullptr
        );
        skyboxCubemapLayerPipeline_ = VK_NULL_HANDLE;
    }
    for(VkFramebuffer& framebuffer : skyboxEnvBakeFramebuffers_){
        if(framebuffer != VK_NULL_HANDLE){
            vkDestroyFramebuffer(device_, framebuffer, nullptr);
            framebuffer = VK_NULL_HANDLE;
        }
    }
    for(GpuTexture& face : skyboxEnvBakeFaces_){
        if(face.view != VK_NULL_HANDLE){
            vkDestroyImageView(device_, face.view, nullptr);
            face.view = VK_NULL_HANDLE;
        }
        if(face.image != VK_NULL_HANDLE){
            vkDestroyImage(device_, face.image, nullptr);
            face.image = VK_NULL_HANDLE;
        }
        if(face.memory != VK_NULL_HANDLE){
            vkFreeMemory(device_, face.memory, nullptr);
            face.memory = VK_NULL_HANDLE;
        }
    }
    if(skyboxNoImageLayout_ != VK_NULL_HANDLE){
        vkDestroyPipelineLayout(
            device_,
            skyboxNoImageLayout_,
            nullptr
        );
        skyboxNoImageLayout_ = VK_NULL_HANDLE;
    }
    if(skyboxCubemapLayout_ != VK_NULL_HANDLE){
        vkDestroyPipelineLayout(
            device_,
            skyboxCubemapLayout_,
            nullptr
        );
        skyboxCubemapLayout_ = VK_NULL_HANDLE;
    }
    if(skyboxDescriptorPool_ != VK_NULL_HANDLE){
        vkDestroyDescriptorPool(
            device_,
            skyboxDescriptorPool_,
            nullptr
        );
        skyboxDescriptorPool_ = VK_NULL_HANDLE;
        skyboxFallbackEnvSet_ = VK_NULL_HANDLE;
        skyboxBakedEnvSet_ = VK_NULL_HANDLE;
    }
    if(skyboxCubemapSetLayout_ != VK_NULL_HANDLE){
        vkDestroyDescriptorSetLayout(
            device_,
            skyboxCubemapSetLayout_,
            nullptr
        );
        skyboxCubemapSetLayout_ = VK_NULL_HANDLE;
    }
    if(skyboxFallbackTexture_.view != VK_NULL_HANDLE){
        vkDestroyImageView(
            device_,
            skyboxFallbackTexture_.view,
            nullptr
        );
        skyboxFallbackTexture_.view = VK_NULL_HANDLE;
    }
    if(skyboxFallbackTexture_.image != VK_NULL_HANDLE){
        vkDestroyImage(
            device_,
            skyboxFallbackTexture_.image,
            nullptr
        );
        skyboxFallbackTexture_.image = VK_NULL_HANDLE;
    }
    if(skyboxFallbackTexture_.memory != VK_NULL_HANDLE){
        vkFreeMemory(
            device_,
            skyboxFallbackTexture_.memory,
            nullptr
        );
        skyboxFallbackTexture_.memory = VK_NULL_HANDLE;
    }
}

Engine::Impl::GpuSkyboxResource* Engine::Impl::ensureSkyboxResource(
    SkyboxMode mode,
    const std::string& relativePath
){
    if(mode == SkyboxMode::SolidColor || relativePath.empty()){
        return nullptr;
    }

    std::filesystem::path jsonPath;
    std::string key;
    if(!resolveSkyboxJsonPath(mode, relativePath, jsonPath, key)){
        const std::string warnKey =
            skyboxResourceKey(mode, relativePath);
        if(warnedSkyboxes_.insert(warnKey).second){
            std::fprintf(
                stderr,
                "[engine] skybox '%s' is not a relative JSON under Assets/Skyboxes\n",
                relativePath.c_str()
            );
        }
        return nullptr;
    }

    const auto found = skyboxResources_.find(key);
    if(found != skyboxResources_.end()){
        return &found->second;
    }

    GpuSkyboxResource resource;
    resource.mode = mode;
    resource.jsonPath = jsonPath;
    resource.valid = false;

    const auto finish = [&]() -> GpuSkyboxResource*{
        auto result = skyboxResources_.emplace(
            key,
            std::move(resource)
        );
        return &result.first->second;
    };

    if(skyboxNoImageLayout_ == VK_NULL_HANDLE ||
       skyboxFallbackTexture_.view == VK_NULL_HANDLE){
        if(warnedSkyboxes_.insert(key).second){
            std::fprintf(
                stderr,
                "[engine] skybox pipelines are unavailable; using clearColor\n"
            );
        }
        return finish();
    }

    std::ifstream input(jsonPath, std::ios::binary);
    if(!input){
        if(warnedSkyboxes_.insert(key).second){
            std::fprintf(
                stderr,
                "[engine] skybox JSON '%s' cannot be read\n",
                jsonPath.generic_u8string().c_str()
            );
        }
        return finish();
    }
    nlohmann::json document =
        nlohmann::json::parse(input, nullptr, false);
    if(document.is_discarded() || !document.is_object()){
        if(warnedSkyboxes_.insert(key).second){
            std::fprintf(
                stderr,
                "[engine] skybox JSON '%s' is not valid JSON\n",
                jsonPath.generic_u8string().c_str()
            );
        }
        return finish();
    }

    const std::string expectedFormat = mode == SkyboxMode::Cubemap
        ? "engineg.skybox.cubemap"
        : "engineg.skybox.shader";
    const auto format = document.find("format");
    if(format == document.end() || !format->is_string() ||
       format->get<std::string>() != expectedFormat){
        if(warnedSkyboxes_.insert(key).second){
            std::fprintf(
                stderr,
                "[engine] skybox JSON '%s' must use format '%s'\n",
                jsonPath.generic_u8string().c_str(),
                expectedFormat.c_str()
            );
        }
        return finish();
    }
    const auto version = document.find("version");
    if(version != document.end() &&
       (!version->is_number_integer() ||
        version->get<long long>() != 1)){
        if(warnedSkyboxes_.insert(key).second){
            std::fprintf(
                stderr,
                "[engine] skybox JSON '%s' must use version 1\n",
                jsonPath.generic_u8string().c_str()
            );
        }
        return finish();
    }

    const std::filesystem::path skyboxRoot =
        std::filesystem::absolute(skyboxAssetRootPath())
            .lexically_normal();
    const auto resolveReference =
        [&](const std::string& raw, std::filesystem::path& out) -> bool{
            if(!safeRelativeAssetPath(raw)){
                return false;
            }
            const std::filesystem::path candidate = (
                jsonPath.parent_path() /
                std::filesystem::u8path(raw)
            ).lexically_normal();
            const std::filesystem::path absoluteCandidate =
                std::filesystem::absolute(candidate)
                    .lexically_normal();
            const std::filesystem::path relativeToRoot =
                absoluteCandidate.lexically_relative(skyboxRoot);
            if(relativeToRoot.empty() ||
               *relativeToRoot.begin() ==
                    std::filesystem::path("..")){
                return false;
            }
            std::error_code error;
            if(!std::filesystem::is_regular_file(
                   absoluteCandidate,
                   error
               ) || error){
                return false;
            }
            out = absoluteCandidate;
            return true;
        };

    if(mode == SkyboxMode::Cubemap){
        const auto faces = document.find("faces");
        if(faces == document.end() || !faces->is_object()){
            if(warnedSkyboxes_.insert(key).second){
                std::fprintf(
                    stderr,
                    "[engine] cubemap skybox '%s' has no faces object\n",
                    jsonPath.generic_u8string().c_str()
                );
            }
            return finish();
        }

        static const char* const faceNames[] = {
            "positiveX", "negativeX", "positiveY",
            "negativeY", "positiveZ", "negativeZ"
        };
        for(size_t faceIndex = 0; faceIndex < 6; ++faceIndex){
            const auto face = faces->find(faceNames[faceIndex]);
            if(face == faces->end() ||
               face->is_null() ||
               !face->is_string()){
                continue;
            }
            const std::string facePath = face->get<std::string>();
            if(facePath.empty()){
                continue;
            }
            std::filesystem::path resolvedPath;
            if(!resolveReference(facePath, resolvedPath)){
                if(warnedSkyboxes_.insert(
                       key + "|" + faceNames[faceIndex]
                   ).second){
                    std::fprintf(
                        stderr,
                        "[engine] skybox face '%s' file '%s' was not found under Assets/Skyboxes\n",
                        faceNames[faceIndex],
                        facePath.c_str()
                    );
                }
                continue;
            }

            int width = 0;
            int height = 0;
            int channels = 0;
            stbi_set_flip_vertically_on_load(0);
            stbi_uc* pixels = stbi_load(
                resolvedPath.u8string().c_str(),
                &width,
                &height,
                &channels,
                4
            );
            stbi_set_flip_vertically_on_load(1);
            if(pixels == nullptr || width <= 0 || height <= 0){
                if(warnedSkyboxes_.insert(
                       key + "|" + faceNames[faceIndex]
                   ).second){
                    std::fprintf(
                        stderr,
                        "[engine] skybox face '%s' image '%s' could not be decoded\n",
                        faceNames[faceIndex],
                        facePath.c_str()
                    );
                }
                if(pixels != nullptr){
                    stbi_image_free(pixels);
                }
                continue;
            }

            try{
                resource.faces[faceIndex] =
                    createSkyboxTextureFromPixels(
                        pixels,
                        width,
                        height
                    );
                const std::size_t pixelCount =
                    static_cast<std::size_t>(width) *
                    static_cast<std::size_t>(height);
                if(pixelCount > 0){
                    glm::vec3 faceAverage(0.0f);
                    for(std::size_t pixel = 0; pixel < pixelCount; ++pixel){
                        for(int channel = 0; channel < 3; ++channel){
                            faceAverage[channel] += srgbToLinear(
                                static_cast<float>(
                                    pixels[pixel * 4 + channel]
                                ) / 255.0f
                            );
                        }
                    }
                    faceAverage /= static_cast<float>(pixelCount);
                    resource.averageColor +=
                        faceAverage / 6.0f;
                }
            }catch(const std::exception& error){
                std::fprintf(
                    stderr,
                    "[engine] skybox face '%s' upload failed: %s\n",
                    faceNames[faceIndex],
                    error.what()
                );
            }
            stbi_image_free(pixels);
        }

        if(skyboxCubemapSetLayout_ != VK_NULL_HANDLE &&
           skyboxDescriptorPool_ != VK_NULL_HANDLE){
            VkDescriptorSetAllocateInfo allocateInfo{};
            allocateInfo.sType =
                VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            allocateInfo.descriptorPool = skyboxDescriptorPool_;
            allocateInfo.descriptorSetCount = 1;
            allocateInfo.pSetLayouts = &skyboxCubemapSetLayout_;
            if(vkAllocateDescriptorSets(
                   device_,
                   &allocateInfo,
                   &resource.descriptorSet
               ) == VK_SUCCESS){
                std::array<VkDescriptorImageInfo, 6> imageInfos{};
                for(size_t faceIndex = 0; faceIndex < 6; ++faceIndex){
                    imageInfos[faceIndex].sampler = textureSampler_;
                    imageInfos[faceIndex].imageView =
                        resource.faces[faceIndex].view != VK_NULL_HANDLE
                            ? resource.faces[faceIndex].view
                            : skyboxFallbackTexture_.view;
                    imageInfos[faceIndex].imageLayout =
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                }
                VkWriteDescriptorSet write{};
                write.sType =
                    VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                write.dstSet = resource.descriptorSet;
                write.dstBinding = 0;
                write.dstArrayElement = 0;
                write.descriptorCount = 6;
                write.descriptorType =
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                write.pImageInfo = imageInfos.data();
                vkUpdateDescriptorSets(
                    device_,
                    1,
                    &write,
                    0,
                    nullptr
                );
                resource.valid = true;
            }
        }
        if(!resource.valid && warnedSkyboxes_.insert(key).second){
            std::fprintf(
                stderr,
                "[engine] cubemap skybox '%s' could not be loaded; using clearColor\n",
                jsonPath.generic_u8string().c_str()
            );
        }
        return finish();
    }

    const auto fragment = document.find("fragment");
    if(fragment == document.end() || !fragment->is_string() ||
       fragment->get<std::string>().empty()){
        if(warnedSkyboxes_.insert(key).second){
            std::fprintf(
                stderr,
                "[engine] shader skybox '%s' has no fragment shader\n",
                jsonPath.generic_u8string().c_str()
            );
        }
        return finish();
    }

    std::filesystem::path fragmentPath;
    if(!resolveReference(fragment->get<std::string>(), fragmentPath)){
        if(warnedSkyboxes_.insert(key).second){
            std::fprintf(
                stderr,
                "[engine] shader skybox '%s' fragment file was not found\n",
                jsonPath.generic_u8string().c_str()
            );
        }
        return finish();
    }

    std::vector<uint32_t> vertexCode;
    const auto vertex = document.find("vertex");
    try{
        if(vertex != document.end() &&
           vertex->is_string() &&
           !vertex->get<std::string>().empty()){
            std::filesystem::path vertexPath;
            if(!resolveReference(vertex->get<std::string>(), vertexPath)){
                if(warnedSkyboxes_.insert(key).second){
                    std::fprintf(
                        stderr,
                        "[engine] shader skybox '%s' vertex file was not found\n",
                        jsonPath.generic_u8string().c_str()
                    );
                }
                return finish();
            }
            vertexCode = readSpirv(vertexPath);
        }else{
            vertexCode = readSpirv(
                findShaderDirectory() / "skybox.vert.spv"
            );
        }
        const std::vector<uint32_t> fragmentCode =
            readSpirv(fragmentPath);
        resource.shaderPipeline = createSkyboxGraphicsPipeline(
            renderPass_,
            skyboxNoImageLayout_,
            vertexCode,
            fragmentCode,
            true
        );
        resource.shaderNoBlendPipeline = createSkyboxGraphicsPipeline(
            renderPass_,
            skyboxNoImageLayout_,
            vertexCode,
            fragmentCode,
            false
        );
        if(imageToolRenderPass_ != VK_NULL_HANDLE){
            resource.shaderLayerPipeline =
                createSkyboxGraphicsPipeline(
                    imageToolRenderPass_,
                    skyboxNoImageLayout_,
                    vertexCode,
                    fragmentCode,
                    false
                );
        }
        resource.valid = true;
    }catch(const std::exception& error){
        if(warnedSkyboxes_.insert(key).second){
            std::fprintf(
                stderr,
                "[engine] shader skybox '%s' failed: %s\n",
                jsonPath.generic_u8string().c_str(),
                error.what()
            );
        }
    }
    return finish();
}

const Engine::Impl::GpuSkyboxResource* Engine::Impl::findSkyboxResource(
    SkyboxMode mode,
    const std::string& relativePath
) const{
    if(mode == SkyboxMode::SolidColor || relativePath.empty()){
        return nullptr;
    }
    std::filesystem::path jsonPath;
    std::string key;
    if(!resolveSkyboxJsonPath(mode, relativePath, jsonPath, key)){
        return nullptr;
    }
    const auto found = skyboxResources_.find(key);
    return found != skyboxResources_.end()
        ? &found->second
        : nullptr;
}

void Engine::Impl::ensureCameraSkyboxResources(
    const std::vector<CameraView>& cameras
){
    for(const CameraView& cameraView : cameras){
        ensureSkyboxResource(
            cameraView.camera.skyboxMode,
            cameraView.camera.skybox
        );
    }
}

void Engine::Impl::drawSkyboxBackground(
    VkCommandBuffer commandBuffer,
    const CameraView& cameraView,
    const GpuSkyboxResource* resource,
    bool drawBase,
    bool blendLayer
){
    if(cameraView.camera.skyboxMode == SkyboxMode::SolidColor &&
       !drawBase){
        return;
    }
    if(skyboxNoImageLayout_ == VK_NULL_HANDLE){
        return;
    }

    const Camera& camera = cameraView.camera;
    SkyboxPushConstants constants{};
    constants.inverseViewProjection = glm::inverse(
        cameraView.viewProjection
    );
    constants.cameraPosition = glm::vec4(
        cameraView.worldMatrix[3].x,
        cameraView.worldMatrix[3].y,
        cameraView.worldMatrix[3].z,
        1.0f
    );
    constants.timeVariant = glm::ivec4(
        camera.skyboxTime,
        camera.skyboxVariant,
        0,
        0
    );
    constants.clearColor = glm::vec4(
        static_cast<float>(camera.clearColor.x),
        static_cast<float>(camera.clearColor.y),
        static_cast<float>(camera.clearColor.z),
        static_cast<float>(camera.clearColor.w)
    );

    if(drawBase && skyboxSolidPipeline_ != VK_NULL_HANDLE){
        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            skyboxSolidPipeline_
        );
        vkCmdPushConstants(
            commandBuffer,
            skyboxNoImageLayout_,
            VK_SHADER_STAGE_VERTEX_BIT |
                VK_SHADER_STAGE_FRAGMENT_BIT,
            0,
            sizeof(constants),
            &constants
        );
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);
    }

    if(resource == nullptr || !resource->valid){
        return;
    }
    if(camera.skyboxMode == SkyboxMode::Cubemap){
        const VkPipeline cubemapPipeline = blendLayer
            ? skyboxCubemapPipeline_
            : skyboxCubemapNoBlendPipeline_;
        if(cubemapPipeline == VK_NULL_HANDLE ||
           resource->descriptorSet == VK_NULL_HANDLE){
            return;
        }
        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            cubemapPipeline
        );
        vkCmdBindDescriptorSets(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            skyboxCubemapLayout_,
            0,
            1,
            &resource->descriptorSet,
            0,
            nullptr
        );
        vkCmdPushConstants(
            commandBuffer,
            skyboxCubemapLayout_,
            VK_SHADER_STAGE_VERTEX_BIT |
                VK_SHADER_STAGE_FRAGMENT_BIT,
            0,
            sizeof(constants),
            &constants
        );
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);
    }else if(camera.skyboxMode == SkyboxMode::Shader){
        const VkPipeline shaderPipeline = blendLayer
            ? resource->shaderPipeline
            : resource->shaderNoBlendPipeline;
        if(shaderPipeline == VK_NULL_HANDLE){
            return;
        }
        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            shaderPipeline
        );
        vkCmdPushConstants(
            commandBuffer,
            skyboxNoImageLayout_,
            VK_SHADER_STAGE_VERTEX_BIT |
                VK_SHADER_STAGE_FRAGMENT_BIT,
            0,
            sizeof(constants),
            &constants
        );
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);
    }
}

void Engine::Impl::recordSkyboxEnvironmentBake(
    VkCommandBuffer commandBuffer,
    const CameraView& cameraView,
    const GpuSkyboxResource& resource
){
    if(imageToolRenderPass_ == VK_NULL_HANDLE ||
       resource.shaderLayerPipeline == VK_NULL_HANDLE ||
       skyboxNoImageLayout_ == VK_NULL_HANDLE){
        return;
    }

    static const glm::vec3 faceDirections[6] = {
        glm::vec3(1.0f, 0.0f, 0.0f),
        glm::vec3(-1.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, -1.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, 1.0f),
        glm::vec3(0.0f, 0.0f, -1.0f)
    };
    static const glm::vec3 faceUps[6] = {
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, 1.0f),
        glm::vec3(0.0f, 0.0f, -1.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f)
    };

    glm::mat4 projection = glm::perspective(
        glm::radians(90.0f),
        1.0f,
        0.01f,
        10.0f
    );
    projection[1][1] *= -1.0f;

    for(int faceIndex = 0; faceIndex < 6; ++faceIndex){
        if(skyboxEnvBakeFramebuffers_[faceIndex] == VK_NULL_HANDLE){
            continue;
        }
        const glm::mat4 view = glm::lookAt(
            glm::vec3(0.0f),
            faceDirections[faceIndex],
            faceUps[faceIndex]
        );
        const glm::mat4 viewProjection = projection * view;
        SkyboxPushConstants constants{};
        constants.inverseViewProjection = glm::inverse(viewProjection);
        constants.cameraPosition = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        constants.timeVariant = glm::ivec4(
            cameraView.camera.skyboxTime,
            cameraView.camera.skyboxVariant,
            0,
            0
        );
        constants.clearColor = glm::vec4(
            static_cast<float>(cameraView.camera.clearColor.x),
            static_cast<float>(cameraView.camera.clearColor.y),
            static_cast<float>(cameraView.camera.clearColor.z),
            static_cast<float>(cameraView.camera.clearColor.w)
        );

        VkRenderPassBeginInfo renderPassInfo{};
        renderPassInfo.sType =
            VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        renderPassInfo.renderPass = imageToolRenderPass_;
        renderPassInfo.framebuffer =
            skyboxEnvBakeFramebuffers_[faceIndex];
        renderPassInfo.renderArea.offset = {0, 0};
        renderPassInfo.renderArea.extent = {
            kSkyboxEnvironmentSize,
            kSkyboxEnvironmentSize
        };
        vkCmdBeginRenderPass(
            commandBuffer,
            &renderPassInfo,
            VK_SUBPASS_CONTENTS_INLINE
        );

        VkClearAttachment clearAttachment{};
        clearAttachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        clearAttachment.clearValue.color.float32[0] = 0.0f;
        clearAttachment.clearValue.color.float32[1] = 0.0f;
        clearAttachment.clearValue.color.float32[2] = 0.0f;
        clearAttachment.clearValue.color.float32[3] = 0.0f;
        VkClearRect clearRect{};
        clearRect.rect.offset = {0, 0};
        clearRect.rect.extent = {
            kSkyboxEnvironmentSize,
            kSkyboxEnvironmentSize
        };
        clearRect.baseArrayLayer = 0;
        clearRect.layerCount = 1;
        vkCmdClearAttachments(
            commandBuffer,
            1,
            &clearAttachment,
            1,
            &clearRect
        );

        VkViewport viewport{};
        viewport.width = static_cast<float>(kSkyboxEnvironmentSize);
        viewport.height = static_cast<float>(kSkyboxEnvironmentSize);
        viewport.maxDepth = 1.0f;
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
        VkRect2D scissor{};
        scissor.extent = {
            kSkyboxEnvironmentSize,
            kSkyboxEnvironmentSize
        };
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            resource.shaderLayerPipeline
        );
        vkCmdPushConstants(
            commandBuffer,
            skyboxNoImageLayout_,
            VK_SHADER_STAGE_VERTEX_BIT |
                VK_SHADER_STAGE_FRAGMENT_BIT,
            0,
            sizeof(constants),
            &constants
        );
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);
        vkCmdEndRenderPass(commandBuffer);
    }

    for(const GpuTexture& face : skyboxEnvBakeFaces_){
        if(face.image == VK_NULL_HANDLE){
            continue;
        }
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = face.image;
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.baseMipLevel = 0;
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.baseArrayLayer = 0;
        barrier.subresourceRange.layerCount = 1;
        barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(
            commandBuffer,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            0,
            0,
            nullptr,
            0,
            nullptr,
            1,
            &barrier
        );
    }
}

glm::vec3 Engine::Impl::computeShaderSkyboxAmbient(
    const CameraView& cameraView,
    const GpuSkyboxResource& resource
){
    const glm::vec3 fallback(
        static_cast<float>(cameraView.camera.clearColor.x),
        static_cast<float>(cameraView.camera.clearColor.y),
        static_cast<float>(cameraView.camera.clearColor.z)
    );
    if(imageToolRenderPass_ == VK_NULL_HANDLE ||
       skyboxNoImageLayout_ == VK_NULL_HANDLE ||
       resource.shaderLayerPipeline == VK_NULL_HANDLE ||
       !isRgba8OrBgra8Format(swapchainFormat_)){
        return fallback;
    }
    for(int faceIndex = 0; faceIndex < 6; ++faceIndex){
        if(skyboxEnvBakeFaces_[faceIndex].image == VK_NULL_HANDLE ||
           skyboxEnvBakeFaces_[faceIndex].view == VK_NULL_HANDLE ||
           skyboxEnvBakeFramebuffers_[faceIndex] == VK_NULL_HANDLE){
            return fallback;
        }
    }

    // These probe targets are shared with the ray-tracing environment pass.
    // Finish the previous frame before overwriting them.
    checkVk(
        vkQueueWaitIdle(graphicsQueue_),
        "vkQueueWaitIdle(skybox ambient prepare)"
    );

    constexpr uint32_t probeSize = 16;
    const uint32_t faceBytes = probeSize * probeSize * 4;
    const VkDeviceSize stagingSize =
        static_cast<VkDeviceSize>(faceBytes) * 6;

    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    createBuffer(
        stagingSize,
        VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        stagingBuffer,
        stagingMemory
    );

    VkCommandBufferAllocateInfo allocateInfo{};
    allocateInfo.sType =
        VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocateInfo.commandPool = commandPool_;
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandBufferCount = 1;
    VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
    checkVk(
        vkAllocateCommandBuffers(
            device_,
            &allocateInfo,
            &commandBuffer
        ),
        "vkAllocateCommandBuffers(skybox ambient)"
    );

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    checkVk(
        vkBeginCommandBuffer(commandBuffer, &beginInfo),
        "vkBeginCommandBuffer(skybox ambient)"
    );

    static const glm::vec3 faceDirections[6] = {
        glm::vec3(1.0f, 0.0f, 0.0f),
        glm::vec3(-1.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, -1.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, 1.0f),
        glm::vec3(0.0f, 0.0f, -1.0f)
    };
    static const glm::vec3 faceUps[6] = {
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, 1.0f),
        glm::vec3(0.0f, 0.0f, -1.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f)
    };
    glm::mat4 projection = glm::perspective(
        glm::radians(90.0f),
        1.0f,
        0.01f,
        10.0f
    );
    projection[1][1] *= -1.0f;

    for(int faceIndex = 0; faceIndex < 6; ++faceIndex){
        const glm::mat4 view = glm::lookAt(
            glm::vec3(0.0f),
            faceDirections[faceIndex],
            faceUps[faceIndex]
        );
        SkyboxPushConstants constants{};
        constants.inverseViewProjection =
            glm::inverse(projection * view);
        constants.cameraPosition = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        constants.timeVariant = glm::ivec4(
            cameraView.camera.skyboxTime,
            cameraView.camera.skyboxVariant,
            0,
            0
        );
        constants.clearColor = glm::vec4(
            static_cast<float>(cameraView.camera.clearColor.x),
            static_cast<float>(cameraView.camera.clearColor.y),
            static_cast<float>(cameraView.camera.clearColor.z),
            static_cast<float>(cameraView.camera.clearColor.w)
        );

        VkRenderPassBeginInfo renderPassInfo{};
        renderPassInfo.sType =
            VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        renderPassInfo.renderPass = imageToolRenderPass_;
        renderPassInfo.framebuffer =
            skyboxEnvBakeFramebuffers_[faceIndex];
        renderPassInfo.renderArea.offset = {0, 0};
        renderPassInfo.renderArea.extent = {probeSize, probeSize};
        vkCmdBeginRenderPass(
            commandBuffer,
            &renderPassInfo,
            VK_SUBPASS_CONTENTS_INLINE
        );

        VkClearAttachment clearAttachment{};
        clearAttachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        clearAttachment.clearValue.color.float32[0] = 0.0f;
        clearAttachment.clearValue.color.float32[1] = 0.0f;
        clearAttachment.clearValue.color.float32[2] = 0.0f;
        clearAttachment.clearValue.color.float32[3] = 0.0f;
        VkClearRect clearRect{};
        clearRect.rect.offset = {0, 0};
        clearRect.rect.extent = {probeSize, probeSize};
        clearRect.baseArrayLayer = 0;
        clearRect.layerCount = 1;
        vkCmdClearAttachments(
            commandBuffer,
            1,
            &clearAttachment,
            1,
            &clearRect
        );

        VkViewport viewport{};
        viewport.width = static_cast<float>(probeSize);
        viewport.height = static_cast<float>(probeSize);
        viewport.maxDepth = 1.0f;
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
        VkRect2D scissor{};
        scissor.extent = {probeSize, probeSize};
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            resource.shaderLayerPipeline
        );
        vkCmdPushConstants(
            commandBuffer,
            skyboxNoImageLayout_,
            VK_SHADER_STAGE_VERTEX_BIT |
                VK_SHADER_STAGE_FRAGMENT_BIT,
            0,
            sizeof(constants),
            &constants
        );
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);
        vkCmdEndRenderPass(commandBuffer);

        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = skyboxEnvBakeFaces_[faceIndex].image;
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.baseMipLevel = 0;
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.baseArrayLayer = 0;
        barrier.subresourceRange.layerCount = 1;
        barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        vkCmdPipelineBarrier(
            commandBuffer,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            0,
            0,
            nullptr,
            0,
            nullptr,
            1,
            &barrier
        );

        VkBufferImageCopy copyRegion{};
        copyRegion.bufferOffset =
            static_cast<VkDeviceSize>(faceIndex) * faceBytes;
        copyRegion.imageSubresource.aspectMask =
            VK_IMAGE_ASPECT_COLOR_BIT;
        copyRegion.imageSubresource.mipLevel = 0;
        copyRegion.imageSubresource.baseArrayLayer = 0;
        copyRegion.imageSubresource.layerCount = 1;
        copyRegion.imageOffset = {0, 0, 0};
        copyRegion.imageExtent = {probeSize, probeSize, 1};
        vkCmdCopyImageToBuffer(
            commandBuffer,
            skyboxEnvBakeFaces_[faceIndex].image,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            stagingBuffer,
            1,
            &copyRegion
        );

        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(
            commandBuffer,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            0,
            0,
            nullptr,
            0,
            nullptr,
            1,
            &barrier
        );
    }

    checkVk(
        vkEndCommandBuffer(commandBuffer),
        "vkEndCommandBuffer(skybox ambient)"
    );
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer;
    checkVk(
        vkQueueSubmit(graphicsQueue_, 1, &submitInfo, VK_NULL_HANDLE),
        "vkQueueSubmit(skybox ambient)"
    );
    checkVk(
        vkQueueWaitIdle(graphicsQueue_),
        "vkQueueWaitIdle(skybox ambient)"
    );

    void* mapped = nullptr;
    checkVk(
        vkMapMemory(
            device_,
            stagingMemory,
            0,
            stagingSize,
            0,
            &mapped
        ),
        "vkMapMemory(skybox ambient)"
    );
    const uint8_t* bytes = static_cast<const uint8_t*>(mapped);
    const bool bgra = isBgra8Format(swapchainFormat_);
    const bool srgb = isSrgbFormat(swapchainFormat_);
    glm::vec3 average(0.0f);
    const uint32_t pixelCount = probeSize * probeSize * 6;
    for(uint32_t pixel = 0; pixel < pixelCount; ++pixel){
        const uint8_t* p = bytes + pixel * 4;
        float red = static_cast<float>(p[0]) / 255.0f;
        float green = static_cast<float>(p[1]) / 255.0f;
        float blue = static_cast<float>(p[2]) / 255.0f;
        if(bgra){
            std::swap(red, blue);
        }
        if(srgb){
            red = srgbToLinear(red);
            green = srgbToLinear(green);
            blue = srgbToLinear(blue);
        }
        average += glm::vec3(red, green, blue);
    }
    average /= static_cast<float>(pixelCount);
    vkUnmapMemory(device_, stagingMemory);

    vkDestroyBuffer(device_, stagingBuffer, nullptr);
    vkFreeMemory(device_, stagingMemory, nullptr);
    vkFreeCommandBuffers(device_, commandPool_, 1, &commandBuffer);
    return average;
}

void Engine::Impl::createOitRenderPasses(){
    VkAttachmentDescription accumAttachment{};
    accumAttachment.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    accumAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    accumAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    accumAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    accumAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    accumAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    accumAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    accumAttachment.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkAttachmentDescription revealAttachment{};
    revealAttachment.format = VK_FORMAT_R16_SFLOAT;
    revealAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    revealAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    revealAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    revealAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    revealAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    revealAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    revealAttachment.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

    VkAttachmentDescription depthAttachment{};
    depthAttachment.format = depthFormat_;
    depthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    depthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference accumReference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference revealReference{1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference depthReference{2, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

    const VkAttachmentReference colorReferences[] = {accumReference, revealReference};

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 2;
    subpass.pColorAttachments = colorReferences;
    subpass.pDepthStencilAttachment = &depthReference;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependency.dstStageMask =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dependency.dstAccessMask =
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;

    const VkAttachmentDescription oitAttachments[] = {
        accumAttachment,
        revealAttachment,
        depthAttachment
    };

    VkRenderPassCreateInfo oitInfo{};
    oitInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    oitInfo.attachmentCount = 3;
    oitInfo.pAttachments = oitAttachments;
    oitInfo.subpassCount = 1;
    oitInfo.pSubpasses = &subpass;
    oitInfo.dependencyCount = 1;
    oitInfo.pDependencies = &dependency;
    checkVk(vkCreateRenderPass(device_, &oitInfo, nullptr, &oitRenderPass_), "vkCreateRenderPass(OIT)");

    VkAttachmentDescription compositeColor{};
    compositeColor.format = swapchainFormat_;
    compositeColor.samples = VK_SAMPLE_COUNT_1_BIT;
    compositeColor.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    compositeColor.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    compositeColor.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    compositeColor.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    compositeColor.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    compositeColor.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentDescription compositeDepth{};
    compositeDepth.format = depthFormat_;
    compositeDepth.samples = VK_SAMPLE_COUNT_1_BIT;
    compositeDepth.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    compositeDepth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    compositeDepth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    compositeDepth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    compositeDepth.initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    compositeDepth.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference compositeColorReference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference compositeDepthReference{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

    VkSubpassDescription compositeSubpass{};
    compositeSubpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    compositeSubpass.colorAttachmentCount = 1;
    compositeSubpass.pColorAttachments = &compositeColorReference;
    compositeSubpass.pDepthStencilAttachment = &compositeDepthReference;

    VkSubpassDependency compositeDependency{};
    compositeDependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    compositeDependency.dstSubpass = 0;
    compositeDependency.srcStageMask =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    compositeDependency.dstStageMask =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    compositeDependency.dstAccessMask =
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    const VkAttachmentDescription compositeAttachments[] = {
        compositeColor,
        compositeDepth
    };

    VkRenderPassCreateInfo compositeInfo{};
    compositeInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    compositeInfo.attachmentCount = 2;
    compositeInfo.pAttachments = compositeAttachments;
    compositeInfo.subpassCount = 1;
    compositeInfo.pSubpasses = &compositeSubpass;
    compositeInfo.dependencyCount = 1;
    compositeInfo.pDependencies = &compositeDependency;
    checkVk(
        vkCreateRenderPass(device_, &compositeInfo, nullptr, &oitCompositeRenderPass_),
        "vkCreateRenderPass(OIT composite)"
    );
}

void Engine::Impl::createOitResources(){
    createOitRenderPasses();

    auto createColorImage = [&](VkFormat format, VkImage& image, VkDeviceMemory& memory, VkImageView& view){
        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = format;
        imageInfo.extent.width = swapchainExtent_.width;
        imageInfo.extent.height = swapchainExtent_.height;
        imageInfo.extent.depth = 1;
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

        checkVk(vkCreateImage(device_, &imageInfo, nullptr, &image), "vkCreateImage(OIT)");

        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device_, image, &requirements);

        VkMemoryAllocateInfo allocateInfo{};
        allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocateInfo.allocationSize = requirements.size;
        allocateInfo.memoryTypeIndex = findMemoryType(
            requirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
        );

        checkVk(vkAllocateMemory(device_, &allocateInfo, nullptr, &memory), "vkAllocateMemory(OIT)");
        checkVk(vkBindImageMemory(device_, image, memory, 0), "vkBindImageMemory(OIT)");

        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;

        checkVk(vkCreateImageView(device_, &viewInfo, nullptr, &view), "vkCreateImageView(OIT)");
    };

    createColorImage(VK_FORMAT_R16G16B16A16_SFLOAT, oitAccumImage_, oitAccumMemory_, oitAccumView_);
    createColorImage(VK_FORMAT_R16_SFLOAT, oitRevealImage_, oitRevealMemory_, oitRevealView_);

    const VkImageView attachments[] = {oitAccumView_, oitRevealView_, depthImageView_};

    VkFramebufferCreateInfo framebufferInfo{};
    framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebufferInfo.renderPass = oitRenderPass_;
    framebufferInfo.attachmentCount = 3;
    framebufferInfo.pAttachments = attachments;
    framebufferInfo.width = swapchainExtent_.width;
    framebufferInfo.height = swapchainExtent_.height;
    framebufferInfo.layers = 1;
    checkVk(vkCreateFramebuffer(device_, &framebufferInfo, nullptr, &oitFramebuffer_), "vkCreateFramebuffer(OIT)");

    createOitCompositeDescriptors();
    createOitPipelines();
    createUiPipeline();
    createParticle3DPipeline();
}

void Engine::Impl::createOitCompositeDescriptors(){
    VkDescriptorSetLayoutBinding bindings[2]{};
    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.bindingCount = 2;
    layoutInfo.pBindings = bindings;
    checkVk(
        vkCreateDescriptorSetLayout(device_, &layoutInfo, nullptr, &oitCompositeSetLayout_),
        "vkCreateDescriptorSetLayout(OIT)"
    );

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = 2;

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    poolInfo.maxSets = 1;
    checkVk(vkCreateDescriptorPool(device_, &poolInfo, nullptr, &oitCompositePool_), "vkCreateDescriptorPool(OIT)");

    VkDescriptorSetAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocateInfo.descriptorPool = oitCompositePool_;
    allocateInfo.descriptorSetCount = 1;
    allocateInfo.pSetLayouts = &oitCompositeSetLayout_;
    checkVk(vkAllocateDescriptorSets(device_, &allocateInfo, &oitCompositeSet_), "vkAllocateDescriptorSets(OIT)");

    VkDescriptorImageInfo accumInfo{};
    accumInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    accumInfo.imageView = oitAccumView_;
    accumInfo.sampler = textureSampler_;

    VkDescriptorImageInfo revealInfo{};
    revealInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    revealInfo.imageView = oitRevealView_;
    revealInfo.sampler = textureSampler_;

    VkWriteDescriptorSet writes[2]{};
    writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[0].dstSet = oitCompositeSet_;
    writes[0].dstBinding = 0;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[0].descriptorCount = 1;
    writes[0].pImageInfo = &accumInfo;
    writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[1].dstSet = oitCompositeSet_;
    writes[1].dstBinding = 1;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    writes[1].descriptorCount = 1;
    writes[1].pImageInfo = &revealInfo;

    vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
}

void Engine::Impl::createOitPipelines(){
    const std::filesystem::path shaderDirectory = findShaderDirectory();
    const std::vector<uint32_t> vertexCode = readSpirv(shaderDirectory / "mesh.vert.spv");
    const std::vector<uint32_t> oitFragmentCode = readSpirv(shaderDirectory / "mesh_oit.frag.spv");
    const VkShaderModule vertexShader = createShaderModule(vertexCode.data(), vertexCode.size());
    const VkShaderModule oitFragmentShader = createShaderModule(
        oitFragmentCode.data(),
        oitFragmentCode.size()
    );

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexShader;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = oitFragmentShader;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = static_cast<uint32_t>(sizeof(Vertex));
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attributes[3]{};
    attributes[0].location = 0;
    attributes[0].binding = 0;
    attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[0].offset = 0;
    attributes[1].location = 1;
    attributes[1].binding = 0;
    attributes[1].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[1].offset = static_cast<uint32_t>(sizeof(glm::vec3));
    attributes[2].location = 2;
    attributes[2].binding = 0;
    attributes[2].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[2].offset = static_cast<uint32_t>(sizeof(glm::vec3) * 2);

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 3;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_FALSE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkPipelineColorBlendAttachmentState blendAttachments[2]{};
    blendAttachments[0].blendEnable = VK_TRUE;
    blendAttachments[0].srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachments[0].dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachments[0].colorBlendOp = VK_BLEND_OP_ADD;
    blendAttachments[0].srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachments[0].dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachments[0].alphaBlendOp = VK_BLEND_OP_ADD;
    blendAttachments[0].colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    blendAttachments[1].blendEnable = VK_TRUE;
    blendAttachments[1].srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachments[1].dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    blendAttachments[1].colorBlendOp = VK_BLEND_OP_ADD;
    blendAttachments[1].srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachments[1].dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    blendAttachments[1].alphaBlendOp = VK_BLEND_OP_ADD;
    blendAttachments[1].colorWriteMask = VK_COLOR_COMPONENT_R_BIT;

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.attachmentCount = 2;
    colorBlending.pAttachments = blendAttachments;

    const VkDynamicState dynamicStates[] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR
    };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = stages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterization;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &colorBlending;
    pipelineInfo.pDynamicState = &dynamicState;
    pipelineInfo.layout = pipelineLayout_;
    pipelineInfo.renderPass = oitRenderPass_;
    pipelineInfo.subpass = 0;

    checkVk(
        vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &oitPipeline_),
        "vkCreateGraphicsPipelines(OIT)"
    );

    const std::filesystem::path skinVertexPath = shaderDirectory / "mesh_skin.vert.spv";

    if(std::filesystem::is_regular_file(skinVertexPath)){
        const std::vector<uint32_t> skinVertexCode = readSpirv(skinVertexPath);
        const VkShaderModule skinVertexShader = createShaderModule(
            skinVertexCode.data(),
            skinVertexCode.size()
        );

        VkPipelineShaderStageCreateInfo skinStages[2] = {stages[0], stages[1]};
        skinStages[0].module = skinVertexShader;

        VkVertexInputBindingDescription skinBindings[2] = {binding, binding};
        skinBindings[1].binding = 1;
        skinBindings[1].stride = static_cast<uint32_t>(sizeof(GpuInfluenceRange));

        VkVertexInputAttributeDescription skinAttributes[4] = {
            attributes[0],
            attributes[1],
            attributes[2],
            attributes[0]
        };
        skinAttributes[3].location = 3;
        skinAttributes[3].binding = 1;
        skinAttributes[3].format = VK_FORMAT_R32G32_UINT;
        skinAttributes[3].offset = 0;

        VkPipelineVertexInputStateCreateInfo skinVertexInput = vertexInput;
        skinVertexInput.vertexBindingDescriptionCount = 2;
        skinVertexInput.pVertexBindingDescriptions = skinBindings;
        skinVertexInput.vertexAttributeDescriptionCount = 4;
        skinVertexInput.pVertexAttributeDescriptions = skinAttributes;

        VkGraphicsPipelineCreateInfo skinPipelineInfo = pipelineInfo;
        skinPipelineInfo.pStages = skinStages;
        skinPipelineInfo.pVertexInputState = &skinVertexInput;
        skinPipelineInfo.layout = skinnedPipelineLayout_;

        checkVk(
            vkCreateGraphicsPipelines(
                device_,
                VK_NULL_HANDLE,
                1,
                &skinPipelineInfo,
                nullptr,
                &oitSkinPipeline_
            ),
            "vkCreateGraphicsPipelines(OIT skin)"
        );

        vkDestroyShaderModule(device_, skinVertexShader, nullptr);
    }else{
        std::fprintf(stderr, "[engine] mesh_skin.vert.spv not found; OIT skinning disabled\n");
    }

    vkDestroyShaderModule(device_, vertexShader, nullptr);
    vkDestroyShaderModule(device_, oitFragmentShader, nullptr);

    const std::vector<uint32_t> compositeVertexCode = readSpirv(
        shaderDirectory / "oit_composite.vert.spv"
    );
    const std::vector<uint32_t> compositeFragmentCode = readSpirv(
        shaderDirectory / "oit_composite.frag.spv"
    );
    const VkShaderModule compositeVertex = createShaderModule(
        compositeVertexCode.data(),
        compositeVertexCode.size()
    );
    const VkShaderModule compositeFragment = createShaderModule(
        compositeFragmentCode.data(),
        compositeFragmentCode.size()
    );

    VkPipelineShaderStageCreateInfo compositeStages[2]{};
    compositeStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    compositeStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    compositeStages[0].module = compositeVertex;
    compositeStages[0].pName = "main";
    compositeStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    compositeStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    compositeStages[1].module = compositeFragment;
    compositeStages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo compositeVertexInput{};
    compositeVertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineColorBlendAttachmentState compositeBlend{};
    compositeBlend.blendEnable = VK_TRUE;
    compositeBlend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    compositeBlend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    compositeBlend.colorBlendOp = VK_BLEND_OP_ADD;
    compositeBlend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    compositeBlend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    compositeBlend.alphaBlendOp = VK_BLEND_OP_ADD;
    compositeBlend.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo compositeColorBlending{};
    compositeColorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    compositeColorBlending.attachmentCount = 1;
    compositeColorBlending.pAttachments = &compositeBlend;

    VkPipelineDepthStencilStateCreateInfo compositeDepthState{};
    compositeDepthState.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    compositeDepthState.depthTestEnable = VK_FALSE;
    compositeDepthState.depthWriteEnable = VK_FALSE;
    compositeDepthState.stencilTestEnable = VK_FALSE;

    VkPipelineLayoutCreateInfo compositeLayoutInfo{};
    compositeLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    compositeLayoutInfo.setLayoutCount = 1;
    compositeLayoutInfo.pSetLayouts = &oitCompositeSetLayout_;
    checkVk(
        vkCreatePipelineLayout(device_, &compositeLayoutInfo, nullptr, &oitCompositePipelineLayout_),
        "vkCreatePipelineLayout(OIT)"
    );

    VkGraphicsPipelineCreateInfo compositePipelineInfo{};
    compositePipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    compositePipelineInfo.stageCount = 2;
    compositePipelineInfo.pStages = compositeStages;
    compositePipelineInfo.pVertexInputState = &compositeVertexInput;
    compositePipelineInfo.pInputAssemblyState = &inputAssembly;
    compositePipelineInfo.pViewportState = &viewportState;
    compositePipelineInfo.pRasterizationState = &rasterization;
    compositePipelineInfo.pMultisampleState = &multisampling;
    compositePipelineInfo.pDepthStencilState = &compositeDepthState;
    compositePipelineInfo.pColorBlendState = &compositeColorBlending;
    compositePipelineInfo.pDynamicState = &dynamicState;
    compositePipelineInfo.layout = oitCompositePipelineLayout_;
    compositePipelineInfo.renderPass = oitCompositeRenderPass_;
    compositePipelineInfo.subpass = 0;

    checkVk(
        vkCreateGraphicsPipelines(
            device_,
            VK_NULL_HANDLE,
            1,
            &compositePipelineInfo,
            nullptr,
            &oitCompositePipeline_
        ),
        "vkCreateGraphicsPipelines(OIT composite)"
    );

    vkDestroyShaderModule(device_, compositeVertex, nullptr);
    vkDestroyShaderModule(device_, compositeFragment, nullptr);
}

void Engine::Impl::createUiPipeline(){
    const std::filesystem::path shaderDirectory = findShaderDirectory();
    const std::vector<uint32_t> vertexCode = readSpirv(shaderDirectory / "ui_rect.vert.spv");
    const std::vector<uint32_t> fragmentCode = readSpirv(shaderDirectory / "ui_rect.frag.spv");
    const VkShaderModule vertexShader = createShaderModule(vertexCode.data(), vertexCode.size());
    const VkShaderModule fragmentShader = createShaderModule(fragmentCode.data(), fragmentCode.size());

    // Every UI rectangle samples a 2D texture. Solid-color rectangles bind a
    // 1x1 white texture, so one shader family covers rect, sprite, video and
    // particle quads.
    VkDescriptorSetLayoutBinding textureBinding{};
    textureBinding.binding = 0;
    textureBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    textureBinding.descriptorCount = 1;
    textureBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo setLayoutInfo{};
    setLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    setLayoutInfo.bindingCount = 1;
    setLayoutInfo.pBindings = &textureBinding;
    checkVk(
        vkCreateDescriptorSetLayout(
            device_, &setLayoutInfo, nullptr, &uiTextureSetLayout_
        ),
        "vkCreateDescriptorSetLayout(UI textures)"
    );

    constexpr uint32_t kUiTextureSets = 4096;
    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = kUiTextureSets;
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = kUiTextureSets;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    checkVk(
        vkCreateDescriptorPool(device_, &poolInfo, nullptr, &uiTexturePool_),
        "vkCreateDescriptorPool(UI textures)"
    );

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexShader;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentShader;
    stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_FALSE;
    depthStencil.depthWriteEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.blendEnable = VK_TRUE;
    blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
    blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
    blendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    const VkDynamicState dynamicStates[] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR
    };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(UiPushConstants);

    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &uiTextureSetLayout_;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    checkVk(
        vkCreatePipelineLayout(device_, &layoutInfo, nullptr, &uiPipelineLayout_),
        "vkCreatePipelineLayout(UI)"
    );

    const auto createUiGraphicsPipeline = [&](
        VkPipelineColorBlendAttachmentState& attachment,
        VkPipeline& pipeline,
        const char* label
    ){
        VkPipelineColorBlendStateCreateInfo blending{};
        blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blending.attachmentCount = 1;
        blending.pAttachments = &attachment;

        VkGraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2;
        pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &vertexInput;
        pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState;
        pipelineInfo.pRasterizationState = &rasterization;
        pipelineInfo.pMultisampleState = &multisampling;
        pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &blending;
        pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = uiPipelineLayout_;
        pipelineInfo.renderPass = oitCompositeRenderPass_;
        pipelineInfo.subpass = 0;
        checkVk(
            vkCreateGraphicsPipelines(
                device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline
            ),
            label
        );
    };

    createUiGraphicsPipeline(blendAttachment, uiPipeline_, "vkCreateGraphicsPipelines(UI)");

    VkPipelineColorBlendAttachmentState additiveAttachment = blendAttachment;
    additiveAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    additiveAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    additiveAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    additiveAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    createUiGraphicsPipeline(
        additiveAttachment,
        uiAdditivePipeline_,
        "vkCreateGraphicsPipelines(UI additive)"
    );

    uiWhiteTextureSet_ = createUiTextureDescriptor(
        albedoTextures_.empty() ? VK_NULL_HANDLE : albedoTextures_[0].view,
        false
    );

    vkDestroyShaderModule(device_, vertexShader, nullptr);
    vkDestroyShaderModule(device_, fragmentShader, nullptr);
}

void Engine::Impl::createParticle3DPipeline(){
    const std::filesystem::path shaderDirectory = findShaderDirectory();
    const std::vector<uint32_t> vertexCode =
        readSpirv(shaderDirectory / "particle.vert.spv");
    const std::vector<uint32_t> fragmentCode =
        readSpirv(shaderDirectory / "particle.frag.spv");
    const VkShaderModule vertexShader =
        createShaderModule(vertexCode.data(), vertexCode.size());
    const VkShaderModule fragmentShader =
        createShaderModule(fragmentCode.data(), fragmentCode.size());

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexShader;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentShader;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = static_cast<uint32_t>(sizeof(Particle3DVertex));
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attributes[5]{};
    attributes[0].location = 0;
    attributes[0].binding = 0;
    attributes[0].format = VK_FORMAT_R32G32B32_SFLOAT;
    attributes[0].offset = offsetof(Particle3DVertex, center);
    attributes[1].location = 1;
    attributes[1].binding = 0;
    attributes[1].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[1].offset = offsetof(Particle3DVertex, corner);
    attributes[2].location = 2;
    attributes[2].binding = 0;
    attributes[2].format = VK_FORMAT_R32_SFLOAT;
    attributes[2].offset = offsetof(Particle3DVertex, size);
    attributes[3].location = 3;
    attributes[3].binding = 0;
    attributes[3].format = VK_FORMAT_R32G32B32A32_SFLOAT;
    attributes[3].offset = offsetof(Particle3DVertex, color);
    attributes[4].location = 4;
    attributes[4].binding = 0;
    attributes[4].format = VK_FORMAT_R32G32_SFLOAT;
    attributes[4].offset = offsetof(Particle3DVertex, uv);

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount = 5;
    vertexInput.pVertexAttributeDescriptions = attributes;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_FALSE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    depthStencil.stencilTestEnable = VK_FALSE;

    const VkPipelineDynamicStateCreateInfo dynamicState = [](){
        static const VkDynamicState states[] = {
            VK_DYNAMIC_STATE_VIEWPORT,
            VK_DYNAMIC_STATE_SCISSOR
        };
        VkPipelineDynamicStateCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        info.dynamicStateCount = 2;
        info.pDynamicStates = states;
        return info;
    }();

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(Particle3DPushConstants);

    const VkDescriptorSetLayout setLayouts[] = {
        descriptorSetLayout_,
        uiTextureSetLayout_
    };
    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 2;
    layoutInfo.pSetLayouts = setLayouts;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    checkVk(
        vkCreatePipelineLayout(
            device_, &layoutInfo, nullptr, &particle3DPipelineLayout_
        ),
        "vkCreatePipelineLayout(3D particles)"
    );

    const auto createPipeline = [&](
        VkPipelineColorBlendAttachmentState& attachment,
        VkPipeline& pipeline,
        const char* label
    ){
        VkPipelineColorBlendStateCreateInfo blending{};
        blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blending.attachmentCount = 1;
        blending.pAttachments = &attachment;

        VkGraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2;
        pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &vertexInput;
        pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState;
        pipelineInfo.pRasterizationState = &rasterization;
        pipelineInfo.pMultisampleState = &multisampling;
        pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &blending;
        pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = particle3DPipelineLayout_;
        pipelineInfo.renderPass = renderPass_;
        pipelineInfo.subpass = 0;
        checkVk(
            vkCreateGraphicsPipelines(
                device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline
            ),
            label
        );
    };

    VkPipelineColorBlendAttachmentState alphaBlend{};
    alphaBlend.blendEnable = VK_TRUE;
    alphaBlend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    alphaBlend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    alphaBlend.colorBlendOp = VK_BLEND_OP_ADD;
    alphaBlend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    alphaBlend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    alphaBlend.alphaBlendOp = VK_BLEND_OP_ADD;
    alphaBlend.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    createPipeline(
        alphaBlend, particle3DPipeline_, "vkCreateGraphicsPipelines(3D particles)"
    );

    VkPipelineColorBlendAttachmentState additiveBlend = alphaBlend;
    additiveBlend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    additiveBlend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    additiveBlend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    createPipeline(
        additiveBlend,
        particle3DAdditivePipeline_,
        "vkCreateGraphicsPipelines(3D particles additive)"
    );

    vkDestroyShaderModule(device_, vertexShader, nullptr);
    vkDestroyShaderModule(device_, fragmentShader, nullptr);
}

void Engine::Impl::createRayTracingResources(){
    rtExtent_.width = std::max(1u, swapchainExtent_.width);
    rtExtent_.height = std::max(1u, swapchainExtent_.height);

    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    imageInfo.extent.width = rtExtent_.width;
    imageInfo.extent.height = rtExtent_.height;
    imageInfo.extent.depth = 1;
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage =
        VK_IMAGE_USAGE_STORAGE_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT |
        VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    checkVk(vkCreateImage(device_, &imageInfo, nullptr, &rtImage_), "vkCreateImage(RT)");

    VkMemoryRequirements imageRequirements{};
    vkGetImageMemoryRequirements(device_, rtImage_, &imageRequirements);

    VkMemoryAllocateInfo imageAllocateInfo{};
    imageAllocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    imageAllocateInfo.allocationSize = imageRequirements.size;
    imageAllocateInfo.memoryTypeIndex = findMemoryType(
        imageRequirements.memoryTypeBits,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
    );
    checkVk(
        vkAllocateMemory(device_, &imageAllocateInfo, nullptr, &rtImageMemory_),
        "vkAllocateMemory(RT)"
    );
    checkVk(vkBindImageMemory(device_, rtImage_, rtImageMemory_, 0), "vkBindImageMemory(RT)");

    VkImageViewCreateInfo imageViewInfo{};
    imageViewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    imageViewInfo.image = rtImage_;
    imageViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    imageViewInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    imageViewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    imageViewInfo.subresourceRange.levelCount = 1;
    imageViewInfo.subresourceRange.layerCount = 1;
    checkVk(vkCreateImageView(device_, &imageViewInfo, nullptr, &rtImageView_), "vkCreateImageView(RT)");

    rtTriangleBufferSize_ = sizeof(RtTriangle);
    createBuffer(
        rtTriangleBufferSize_,
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        rtTriangleBuffer_,
        rtTriangleMemory_
    );
    checkVk(
        vkMapMemory(device_, rtTriangleMemory_, 0, rtTriangleBufferSize_, 0, &rtTriangleMapped_),
        "vkMapMemory(RT triangles)"
    );
    std::memset(rtTriangleMapped_, 0, static_cast<size_t>(rtTriangleBufferSize_));

    rtMaterialBufferSize_ = sizeof(RtMaterial);
    createBuffer(
        rtMaterialBufferSize_,
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        rtMaterialBuffer_,
        rtMaterialMemory_
    );
    checkVk(
        vkMapMemory(device_, rtMaterialMemory_, 0, rtMaterialBufferSize_, 0, &rtMaterialMapped_),
        "vkMapMemory(RT materials)"
    );
    std::memset(rtMaterialMapped_, 0, static_cast<size_t>(rtMaterialBufferSize_));

    VkDescriptorSetLayoutBinding sceneBindings[4]{};
    for(uint32_t index = 0; index < 2; ++index){
        sceneBindings[index].binding = index;
        sceneBindings[index].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        sceneBindings[index].descriptorCount = 1;
        sceneBindings[index].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    sceneBindings[2].binding = 2;
    sceneBindings[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    sceneBindings[2].descriptorCount = 1;
    sceneBindings[2].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    if(hardwareRayTracingAvailable_){
        sceneBindings[3].binding = 3;
        sceneBindings[3].descriptorType =
            VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        sceneBindings[3].descriptorCount = 1;
        sceneBindings[3].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }

    VkDescriptorSetLayoutCreateInfo sceneLayoutInfo{};
    sceneLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    sceneLayoutInfo.bindingCount = hardwareRayTracingAvailable_ ? 4 : 3;
    sceneLayoutInfo.pBindings = sceneBindings;
    checkVk(
        vkCreateDescriptorSetLayout(device_, &sceneLayoutInfo, nullptr, &rtSceneSetLayout_),
        "vkCreateDescriptorSetLayout(RT)"
    );

    VkDescriptorPoolSize scenePoolSizes[4]{};
    scenePoolSizes[0].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    scenePoolSizes[0].descriptorCount = 1;
    scenePoolSizes[1].type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    scenePoolSizes[1].descriptorCount = 1;
    scenePoolSizes[2].type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    scenePoolSizes[2].descriptorCount = 1;
    if(hardwareRayTracingAvailable_){
        scenePoolSizes[3].type =
            VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        scenePoolSizes[3].descriptorCount = 1;
    }

    VkDescriptorPoolCreateInfo scenePoolInfo{};
    scenePoolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    scenePoolInfo.poolSizeCount =
        hardwareRayTracingAvailable_ ? 4 : 3;
    scenePoolInfo.pPoolSizes = scenePoolSizes;
    scenePoolInfo.maxSets = 1;
    checkVk(vkCreateDescriptorPool(device_, &scenePoolInfo, nullptr, &rtScenePool_), "vkCreateDescriptorPool(RT)");

    VkDescriptorSetAllocateInfo sceneAllocateInfo{};
    sceneAllocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    sceneAllocateInfo.descriptorPool = rtScenePool_;
    sceneAllocateInfo.descriptorSetCount = 1;
    sceneAllocateInfo.pSetLayouts = &rtSceneSetLayout_;
    checkVk(vkAllocateDescriptorSets(device_, &sceneAllocateInfo, &rtSceneSet_), "vkAllocateDescriptorSets(RT)");

    VkDescriptorBufferInfo triangleBufferInfo{};
    triangleBufferInfo.buffer = rtTriangleBuffer_;
    triangleBufferInfo.offset = 0;
    triangleBufferInfo.range = rtTriangleBufferSize_;

    VkDescriptorBufferInfo materialBufferInfo{};
    materialBufferInfo.buffer = rtMaterialBuffer_;
    materialBufferInfo.offset = 0;
    materialBufferInfo.range = rtMaterialBufferSize_;

    VkDescriptorImageInfo imageDescriptorInfo{};
    imageDescriptorInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    imageDescriptorInfo.imageView = rtImageView_;
    imageDescriptorInfo.sampler = VK_NULL_HANDLE;

    VkWriteDescriptorSet sceneWrites[3]{};
    sceneWrites[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    sceneWrites[0].dstSet = rtSceneSet_;
    sceneWrites[0].dstBinding = 0;
    sceneWrites[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    sceneWrites[0].descriptorCount = 1;
    sceneWrites[0].pBufferInfo = &triangleBufferInfo;
    sceneWrites[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    sceneWrites[1].dstSet = rtSceneSet_;
    sceneWrites[1].dstBinding = 1;
    sceneWrites[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    sceneWrites[1].descriptorCount = 1;
    sceneWrites[1].pBufferInfo = &materialBufferInfo;
    sceneWrites[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    sceneWrites[2].dstSet = rtSceneSet_;
    sceneWrites[2].dstBinding = 2;
    sceneWrites[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    sceneWrites[2].descriptorCount = 1;
    sceneWrites[2].pImageInfo = &imageDescriptorInfo;
    vkUpdateDescriptorSets(device_, 3, sceneWrites, 0, nullptr);

    VkDescriptorSetLayout setLayouts[] = {
        descriptorSetLayout_,
        rtSceneSetLayout_,
        skyboxCubemapSetLayout_
    };

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(RtPushConstants);

    VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
    pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayoutInfo.setLayoutCount = 3;
    pipelineLayoutInfo.pSetLayouts = setLayouts;
    pipelineLayoutInfo.pushConstantRangeCount = 1;
    pipelineLayoutInfo.pPushConstantRanges = &pushRange;
    checkVk(
        vkCreatePipelineLayout(device_, &pipelineLayoutInfo, nullptr, &rtPipelineLayout_),
        "vkCreatePipelineLayout(RT)"
    );

    const std::filesystem::path shaderDirectory = findShaderDirectory();
    const std::vector<uint32_t> computeCode = readSpirv(shaderDirectory / "rt.comp.spv");
    const VkShaderModule computeShader = createShaderModule(computeCode.data(), computeCode.size());

    VkPipelineShaderStageCreateInfo computeStage{};
    computeStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    computeStage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    computeStage.module = computeShader;
    computeStage.pName = "main";

    VkComputePipelineCreateInfo computePipelineInfo{};
    computePipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    computePipelineInfo.stage = computeStage;
    computePipelineInfo.layout = rtPipelineLayout_;
    checkVk(
        vkCreateComputePipelines(device_, VK_NULL_HANDLE, 1, &computePipelineInfo, nullptr, &rtPipeline_),
        "vkCreateComputePipelines(RT)"
    );
    // Both built-in ray-tracing variants are compute pipelines. The hardware
    // variant uses VK_KHR_ray_query; the software variant intersects the
    // triangle buffer directly.
    rayTracingAvailable_ = true;
    vkDestroyShaderModule(device_, computeShader, nullptr);

    if(hardwareRayTracingAvailable_){
        try{
            const std::vector<uint32_t> hardwareComputeCode =
                readSpirv(shaderDirectory / "rt_hw.comp.spv");
            const VkShaderModule hardwareComputeShader =
                createShaderModule(
                    hardwareComputeCode.data(),
                    hardwareComputeCode.size()
                );
            VkPipelineShaderStageCreateInfo hardwareStage =
                computeStage;
            hardwareStage.module = hardwareComputeShader;
            VkComputePipelineCreateInfo hardwarePipelineInfo =
                computePipelineInfo;
            hardwarePipelineInfo.stage = hardwareStage;
            checkVk(
                vkCreateComputePipelines(
                    device_,
                    VK_NULL_HANDLE,
                    1,
                    &hardwarePipelineInfo,
                    nullptr,
                    &rtHardwarePipeline_
                ),
                "vkCreateComputePipelines(RT hardware)"
            );
            vkDestroyShaderModule(
                device_,
                hardwareComputeShader,
                nullptr
            );
            createHardwareRayTracingResources();
            writeRayTracingTlasDescriptor();
            std::printf(
                "[engine] ray tracing: hardware acceleration structures enabled\n"
            );
        }catch(const std::exception& exception){
            std::fprintf(
                stderr,
                "[engine] hardware ray tracing initialization failed: %s; "
                "falling back to the software ray tracer\n",
                exception.what()
            );
            if(rtHardwarePipeline_ != VK_NULL_HANDLE){
                vkDestroyPipeline(
                    device_,
                    rtHardwarePipeline_,
                    nullptr
                );
                rtHardwarePipeline_ = VK_NULL_HANDLE;
            }
            destroyHardwareRayTracingResources();
            hardwareRayTracingAvailable_ = false;
        }
    }
    if(!hardwareRayTracingAvailable_ ||
       rtHardwarePipeline_ == VK_NULL_HANDLE){
        std::printf("[engine] ray tracing: software triangle traversal\n");
    }

    rtShaderPipelines_.assign(shaders_.size(), VK_NULL_HANDLE);
    for(std::size_t shaderIndex = 0; shaderIndex < shaders_.size(); ++shaderIndex){
        const ShaderConfig& shaderConfig = shaders_[shaderIndex];
        if(!shaderConfig.hasRayTracingShader()){
            continue;
        }
        try{
            const std::vector<uint32_t> customCode =
                readSpirv(shaderConfig.raytracingPath);
            const VkShaderModule customShader = createShaderModule(
                customCode.data(),
                customCode.size()
            );
            VkPipelineShaderStageCreateInfo customStage = computeStage;
            customStage.module = customShader;
            VkComputePipelineCreateInfo customPipelineInfo =
                computePipelineInfo;
            customPipelineInfo.stage = customStage;
            VkPipeline pipeline = VK_NULL_HANDLE;
            checkVk(
                vkCreateComputePipelines(
                    device_,
                    VK_NULL_HANDLE,
                    1,
                    &customPipelineInfo,
                    nullptr,
                    &pipeline
                ),
                "vkCreateComputePipelines(ray tracing)"
            );
            vkDestroyShaderModule(device_, customShader, nullptr);
            rtShaderPipelines_[shaderIndex] = pipeline;
        }catch(const std::exception& exception){
            std::fprintf(
                stderr,
                "[engine] ray tracing shader %s: %s\n",
                shaderConfig.name.c_str(),
                exception.what()
            );
        }
    }

    VkDescriptorSetLayoutBinding compositeBinding{};
    compositeBinding.binding = 0;
    compositeBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    compositeBinding.descriptorCount = 1;
    compositeBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo compositeLayoutInfo{};
    compositeLayoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    compositeLayoutInfo.bindingCount = 1;
    compositeLayoutInfo.pBindings = &compositeBinding;
    checkVk(
        vkCreateDescriptorSetLayout(device_, &compositeLayoutInfo, nullptr, &rtCompositeSetLayout_),
        "vkCreateDescriptorSetLayout(RT composite)"
    );

    VkDescriptorPoolSize compositePoolSize{};
    compositePoolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    compositePoolSize.descriptorCount = 1;

    VkDescriptorPoolCreateInfo compositePoolInfo{};
    compositePoolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    compositePoolInfo.poolSizeCount = 1;
    compositePoolInfo.pPoolSizes = &compositePoolSize;
    compositePoolInfo.maxSets = 1;
    checkVk(
        vkCreateDescriptorPool(device_, &compositePoolInfo, nullptr, &rtCompositePool_),
        "vkCreateDescriptorPool(RT composite)"
    );

    VkDescriptorSetAllocateInfo compositeAllocateInfo{};
    compositeAllocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    compositeAllocateInfo.descriptorPool = rtCompositePool_;
    compositeAllocateInfo.descriptorSetCount = 1;
    compositeAllocateInfo.pSetLayouts = &rtCompositeSetLayout_;
    checkVk(
        vkAllocateDescriptorSets(device_, &compositeAllocateInfo, &rtCompositeSet_),
        "vkAllocateDescriptorSets(RT composite)"
    );

    VkDescriptorImageInfo sampledImageInfo{};
    sampledImageInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    sampledImageInfo.imageView = rtImageView_;
    sampledImageInfo.sampler = textureSampler_;

    VkWriteDescriptorSet compositeWrite{};
    compositeWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    compositeWrite.dstSet = rtCompositeSet_;
    compositeWrite.dstBinding = 0;
    compositeWrite.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    compositeWrite.descriptorCount = 1;
    compositeWrite.pImageInfo = &sampledImageInfo;
    vkUpdateDescriptorSets(device_, 1, &compositeWrite, 0, nullptr);

    VkPipelineLayoutCreateInfo compositePipelineLayoutInfo{};
    compositePipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    compositePipelineLayoutInfo.setLayoutCount = 1;
    compositePipelineLayoutInfo.pSetLayouts = &rtCompositeSetLayout_;
    checkVk(
        vkCreatePipelineLayout(
            device_,
            &compositePipelineLayoutInfo,
            nullptr,
            &rtCompositePipelineLayout_
        ),
        "vkCreatePipelineLayout(RT composite)"
    );

    const std::vector<uint32_t> compositeVertexCode = readSpirv(
        shaderDirectory / "oit_composite.vert.spv"
    );
    const std::vector<uint32_t> compositeFragmentCode = readSpirv(
        shaderDirectory / "rt_composite.frag.spv"
    );
    const VkShaderModule compositeVertex = createShaderModule(
        compositeVertexCode.data(),
        compositeVertexCode.size()
    );
    const VkShaderModule compositeFragment = createShaderModule(
        compositeFragmentCode.data(),
        compositeFragmentCode.size()
    );

    VkPipelineShaderStageCreateInfo compositeStages[2]{};
    compositeStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    compositeStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    compositeStages[0].module = compositeVertex;
    compositeStages[0].pName = "main";
    compositeStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    compositeStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    compositeStages[1].module = compositeFragment;
    compositeStages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_FALSE;
    depthStencil.depthWriteEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.blendEnable = VK_TRUE;
    blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blendAttachment.dstColorBlendFactor =
        VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
    blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachment.dstAlphaBlendFactor =
        VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
    blendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.attachmentCount = 1;
    colorBlending.pAttachments = &blendAttachment;

    const VkDynamicState dynamicStates[] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR
    };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    VkGraphicsPipelineCreateInfo compositePipelineInfo{};
    compositePipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    compositePipelineInfo.stageCount = 2;
    compositePipelineInfo.pStages = compositeStages;
    compositePipelineInfo.pVertexInputState = &vertexInput;
    compositePipelineInfo.pInputAssemblyState = &inputAssembly;
    compositePipelineInfo.pViewportState = &viewportState;
    compositePipelineInfo.pRasterizationState = &rasterization;
    compositePipelineInfo.pMultisampleState = &multisampling;
    compositePipelineInfo.pDepthStencilState = &depthStencil;
    compositePipelineInfo.pColorBlendState = &colorBlending;
    compositePipelineInfo.pDynamicState = &dynamicState;
    compositePipelineInfo.layout = rtCompositePipelineLayout_;
    compositePipelineInfo.renderPass = oitCompositeRenderPass_;
    compositePipelineInfo.subpass = 0;
    checkVk(
        vkCreateGraphicsPipelines(
            device_,
            VK_NULL_HANDLE,
            1,
            &compositePipelineInfo,
            nullptr,
            &rtCompositePipeline_
        ),
        "vkCreateGraphicsPipelines(RT composite)"
    );

    vkDestroyShaderModule(device_, compositeVertex, nullptr);
    vkDestroyShaderModule(device_, compositeFragment, nullptr);
}

void Engine::Impl::createHardwareRayTracingResources(){
    if(!hardwareRayTracingAvailable_){
        return;
    }

    const VkBufferUsageFlags inputUsage =
        VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
        VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;

    createBuffer(
        sizeof(VkAccelerationStructureInstanceKHR),
        inputUsage,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        rtAsInstanceBuffer_,
        rtAsInstanceMemory_
    );
    checkVk(
        vkMapMemory(
            device_,
            rtAsInstanceMemory_,
            0,
            sizeof(VkAccelerationStructureInstanceKHR),
            0,
            &rtAsInstanceMapped_
        ),
        "vkMapMemory(RT instances)"
    );
    std::memset(
        rtAsInstanceMapped_,
        0,
        sizeof(VkAccelerationStructureInstanceKHR)
    );

    VkBufferDeviceAddressInfo instanceAddressInfo{};
    instanceAddressInfo.sType =
        VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
    instanceAddressInfo.buffer = rtAsInstanceBuffer_;
    rtAsInstanceAddress_ = getBufferDeviceAddress_(
        device_,
        &instanceAddressInfo
    );

    VkAccelerationStructureGeometryInstancesDataKHR instances{};
    instances.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    instances.arrayOfPointers = VK_FALSE;
    instances.data.deviceAddress = rtAsInstanceAddress_;

    VkAccelerationStructureGeometryKHR geometry{};
    geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    geometry.geometry.instances = instances;

    VkAccelerationStructureBuildGeometryInfoKHR buildInfo{};
    buildInfo.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    buildInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    buildInfo.flags =
        VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    buildInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    buildInfo.geometryCount = 1;
    buildInfo.pGeometries = &geometry;

    uint32_t maxInstanceCount = 1;
    VkAccelerationStructureBuildSizesInfoKHR sizes{};
    sizes.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
    getAccelerationStructureBuildSizes_(
        device_,
        VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
        &buildInfo,
        &maxInstanceCount,
        &sizes
    );

    createBuffer(
        sizes.accelerationStructureSize,
        VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
            VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
        rtTlasBuffer_,
        rtTlasMemory_
    );

    VkAccelerationStructureCreateInfoKHR createInfo{};
    createInfo.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
    createInfo.buffer = rtTlasBuffer_;
    createInfo.offset = 0;
    createInfo.size = sizes.accelerationStructureSize;
    createInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    checkVk(
        createAccelerationStructure_(
            device_,
            &createInfo,
            nullptr,
            &rtTlas_
        ),
        "vkCreateAccelerationStructureKHR(TLAS)"
    );

    rtTlasScratchSize_ = sizes.buildScratchSize;
    createBuffer(
        sizes.buildScratchSize + rtScratchAlignment_,
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
            VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
        rtTlasScratchBuffer_,
        rtTlasScratchMemory_
    );
    VkBufferDeviceAddressInfo scratchAddressInfo{};
    scratchAddressInfo.sType =
        VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
    scratchAddressInfo.buffer = rtTlasScratchBuffer_;
    rtTlasScratchAddress_ = alignUp(
        getBufferDeviceAddress_(device_, &scratchAddressInfo),
        static_cast<VkDeviceSize>(rtScratchAlignment_)
    );
}

void Engine::Impl::destroyHardwareRayTracingResources(){
    if(destroyAccelerationStructure_ != nullptr){
        if(rtBlas_ != VK_NULL_HANDLE){
            destroyAccelerationStructure_(device_, rtBlas_, nullptr);
            rtBlas_ = VK_NULL_HANDLE;
        }
        if(rtTlas_ != VK_NULL_HANDLE){
            destroyAccelerationStructure_(device_, rtTlas_, nullptr);
            rtTlas_ = VK_NULL_HANDLE;
        }
    }

    if(rtAsVertexMapped_ != nullptr){
        vkUnmapMemory(device_, rtAsVertexMemory_);
        rtAsVertexMapped_ = nullptr;
    }
    if(rtAsVertexBuffer_ != VK_NULL_HANDLE){
        vkDestroyBuffer(device_, rtAsVertexBuffer_, nullptr);
        rtAsVertexBuffer_ = VK_NULL_HANDLE;
    }
    if(rtAsVertexMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, rtAsVertexMemory_, nullptr);
        rtAsVertexMemory_ = VK_NULL_HANDLE;
    }
    if(rtAsInstanceMapped_ != nullptr){
        vkUnmapMemory(device_, rtAsInstanceMemory_);
        rtAsInstanceMapped_ = nullptr;
    }
    if(rtAsInstanceBuffer_ != VK_NULL_HANDLE){
        vkDestroyBuffer(device_, rtAsInstanceBuffer_, nullptr);
        rtAsInstanceBuffer_ = VK_NULL_HANDLE;
    }
    if(rtAsInstanceMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, rtAsInstanceMemory_, nullptr);
        rtAsInstanceMemory_ = VK_NULL_HANDLE;
    }
    if(rtBlasBuffer_ != VK_NULL_HANDLE){
        vkDestroyBuffer(device_, rtBlasBuffer_, nullptr);
        rtBlasBuffer_ = VK_NULL_HANDLE;
    }
    if(rtBlasMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, rtBlasMemory_, nullptr);
        rtBlasMemory_ = VK_NULL_HANDLE;
    }
    if(rtBlasScratchBuffer_ != VK_NULL_HANDLE){
        vkDestroyBuffer(device_, rtBlasScratchBuffer_, nullptr);
        rtBlasScratchBuffer_ = VK_NULL_HANDLE;
    }
    if(rtBlasScratchMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, rtBlasScratchMemory_, nullptr);
        rtBlasScratchMemory_ = VK_NULL_HANDLE;
    }
    if(rtTlasBuffer_ != VK_NULL_HANDLE){
        vkDestroyBuffer(device_, rtTlasBuffer_, nullptr);
        rtTlasBuffer_ = VK_NULL_HANDLE;
    }
    if(rtTlasMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, rtTlasMemory_, nullptr);
        rtTlasMemory_ = VK_NULL_HANDLE;
    }
    if(rtTlasScratchBuffer_ != VK_NULL_HANDLE){
        vkDestroyBuffer(device_, rtTlasScratchBuffer_, nullptr);
        rtTlasScratchBuffer_ = VK_NULL_HANDLE;
    }
    if(rtTlasScratchMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, rtTlasScratchMemory_, nullptr);
        rtTlasScratchMemory_ = VK_NULL_HANDLE;
    }

    rtAsVertexBufferSize_ = 0;
    rtAsVertexAddress_ = 0;
    rtAsInstanceAddress_ = 0;
    rtBlasTriangleCapacity_ = 0;
    rtBlasAddress_ = 0;
    rtBlasScratchAddress_ = 0;
    rtBlasScratchSize_ = 0;
    rtTlasScratchAddress_ = 0;
    rtTlasScratchSize_ = 0;
}

void Engine::Impl::updateRayTracingBlas(
    const std::vector<RtTriangle>& triangles
){
    if(!hardwareRayTracingAvailable_ ||
       rtHardwarePipeline_ == VK_NULL_HANDLE ||
       triangles.empty()){
        return;
    }

    const uint32_t triangleCount =
        static_cast<uint32_t>(triangles.size());
    if(triangleCount > rtBlasTriangleCapacity_){
        if(rtBlas_ != VK_NULL_HANDLE){
            destroyAccelerationStructure_(device_, rtBlas_, nullptr);
            rtBlas_ = VK_NULL_HANDLE;
        }
        if(rtAsVertexMapped_ != nullptr){
            vkUnmapMemory(device_, rtAsVertexMemory_);
            rtAsVertexMapped_ = nullptr;
        }
        if(rtAsVertexBuffer_ != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, rtAsVertexBuffer_, nullptr);
            rtAsVertexBuffer_ = VK_NULL_HANDLE;
        }
        if(rtAsVertexMemory_ != VK_NULL_HANDLE){
            vkFreeMemory(device_, rtAsVertexMemory_, nullptr);
            rtAsVertexMemory_ = VK_NULL_HANDLE;
        }
        if(rtBlasBuffer_ != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, rtBlasBuffer_, nullptr);
            rtBlasBuffer_ = VK_NULL_HANDLE;
        }
        if(rtBlasMemory_ != VK_NULL_HANDLE){
            vkFreeMemory(device_, rtBlasMemory_, nullptr);
            rtBlasMemory_ = VK_NULL_HANDLE;
        }
        if(rtBlasScratchBuffer_ != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, rtBlasScratchBuffer_, nullptr);
            rtBlasScratchBuffer_ = VK_NULL_HANDLE;
        }
        if(rtBlasScratchMemory_ != VK_NULL_HANDLE){
            vkFreeMemory(device_, rtBlasScratchMemory_, nullptr);
            rtBlasScratchMemory_ = VK_NULL_HANDLE;
        }

        const uint32_t capacity = triangleCount;
        rtAsVertexBufferSize_ =
            static_cast<VkDeviceSize>(capacity) * 3 *
            sizeof(glm::vec3);
        createBuffer(
            rtAsVertexBufferSize_,
            VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
                VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            rtAsVertexBuffer_,
            rtAsVertexMemory_
        );
        checkVk(
            vkMapMemory(
                device_,
                rtAsVertexMemory_,
                0,
                rtAsVertexBufferSize_,
                0,
                &rtAsVertexMapped_
            ),
            "vkMapMemory(RT triangles AS)"
        );
        std::memset(
            rtAsVertexMapped_,
            0,
            static_cast<size_t>(rtAsVertexBufferSize_)
        );

        VkBufferDeviceAddressInfo vertexAddressInfo{};
        vertexAddressInfo.sType =
            VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
        vertexAddressInfo.buffer = rtAsVertexBuffer_;
        rtAsVertexAddress_ = getBufferDeviceAddress_(
            device_,
            &vertexAddressInfo
        );

        VkAccelerationStructureGeometryTrianglesDataKHR triangleData{};
        triangleData.sType =
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
        triangleData.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
        triangleData.vertexData.deviceAddress = rtAsVertexAddress_;
        triangleData.vertexStride = sizeof(glm::vec3);
        triangleData.maxVertex = capacity * 3 - 1;
        triangleData.indexType = VK_INDEX_TYPE_NONE_KHR;

        VkAccelerationStructureGeometryKHR geometry{};
        geometry.sType =
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
        geometry.geometry.triangles = triangleData;

        VkAccelerationStructureBuildGeometryInfoKHR buildInfo{};
        buildInfo.sType =
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
        buildInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        buildInfo.flags =
            VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
        buildInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        buildInfo.geometryCount = 1;
        buildInfo.pGeometries = &geometry;

        uint32_t maxPrimitiveCount = capacity;
        VkAccelerationStructureBuildSizesInfoKHR sizes{};
        sizes.sType =
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
        getAccelerationStructureBuildSizes_(
            device_,
            VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
            &buildInfo,
            &maxPrimitiveCount,
            &sizes
        );

        createBuffer(
            sizes.accelerationStructureSize,
            VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
                VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            rtBlasBuffer_,
            rtBlasMemory_
        );

        VkAccelerationStructureCreateInfoKHR createInfo{};
        createInfo.sType =
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
        createInfo.buffer = rtBlasBuffer_;
        createInfo.offset = 0;
        createInfo.size = sizes.accelerationStructureSize;
        createInfo.type =
            VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
        checkVk(
            createAccelerationStructure_(
                device_,
                &createInfo,
                nullptr,
                &rtBlas_
            ),
            "vkCreateAccelerationStructureKHR(BLAS)"
        );

        VkAccelerationStructureDeviceAddressInfoKHR addressInfo{};
        addressInfo.sType =
            VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
        addressInfo.accelerationStructure = rtBlas_;
        rtBlasAddress_ = getAccelerationStructureDeviceAddress_(
            device_,
            &addressInfo
        );

        rtBlasScratchSize_ = sizes.buildScratchSize;
        createBuffer(
            sizes.buildScratchSize + rtScratchAlignment_,
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            rtBlasScratchBuffer_,
            rtBlasScratchMemory_
        );
        VkBufferDeviceAddressInfo scratchAddressInfo{};
        scratchAddressInfo.sType =
            VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
        scratchAddressInfo.buffer = rtBlasScratchBuffer_;
        rtBlasScratchAddress_ = alignUp(
            getBufferDeviceAddress_(device_, &scratchAddressInfo),
            static_cast<VkDeviceSize>(rtScratchAlignment_)
        );

        rtBlasTriangleCapacity_ = capacity;
    }

    glm::vec3* positions =
        static_cast<glm::vec3*>(rtAsVertexMapped_);
    for(size_t triangleIndex = 0;
        triangleIndex < triangles.size();
        ++triangleIndex){
        const RtTriangle& triangle = triangles[triangleIndex];
        positions[triangleIndex * 3 + 0] =
            glm::vec3(triangle.p0);
        positions[triangleIndex * 3 + 1] =
            glm::vec3(triangle.p1);
        positions[triangleIndex * 3 + 2] =
            glm::vec3(triangle.p2);
    }

    VkAccelerationStructureInstanceKHR instance{};
    instance.transform.matrix[0][0] = 1.0f;
    instance.transform.matrix[1][1] = 1.0f;
    instance.transform.matrix[2][2] = 1.0f;
    instance.mask = 0xFF;
    instance.flags =
        VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
    instance.accelerationStructureReference = rtBlasAddress_;
    std::memcpy(
        rtAsInstanceMapped_,
        &instance,
        sizeof(instance)
    );
}

void Engine::Impl::recordAccelerationStructureBuilds(
    VkCommandBuffer commandBuffer
){
    if(rtHardwarePipeline_ == VK_NULL_HANDLE ||
       rtBlas_ == VK_NULL_HANDLE ||
       rtTlas_ == VK_NULL_HANDLE){
        return;
    }
    const uint32_t triangleCount =
        static_cast<uint32_t>(std::max(rtTriangleCount_, 1));

    VkMemoryBarrier hostBarrier{};
    hostBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    hostBarrier.srcAccessMask = VK_ACCESS_HOST_WRITE_BIT;
    hostBarrier.dstAccessMask =
        VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR |
        VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(
        commandBuffer,
        VK_PIPELINE_STAGE_HOST_BIT,
        VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR |
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        0,
        1,
        &hostBarrier,
        0,
        nullptr,
        0,
        nullptr
    );

    VkAccelerationStructureGeometryTrianglesDataKHR triangleData{};
    triangleData.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
    triangleData.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
    triangleData.vertexData.deviceAddress = rtAsVertexAddress_;
    triangleData.vertexStride = sizeof(glm::vec3);
    // Keep the geometry descriptor identical to the one used for the
    // acceleration-structure size query (which was sized for the full
    // capacity). The build range still limits the active triangles.
    triangleData.maxVertex = rtBlasTriangleCapacity_ * 3 - 1;
    triangleData.indexType = VK_INDEX_TYPE_NONE_KHR;

    VkAccelerationStructureGeometryKHR blasGeometry{};
    blasGeometry.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    blasGeometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
    blasGeometry.geometry.triangles = triangleData;

    VkAccelerationStructureBuildGeometryInfoKHR blasBuildInfo{};
    blasBuildInfo.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    blasBuildInfo.type =
        VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    blasBuildInfo.flags =
        VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    blasBuildInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    blasBuildInfo.geometryCount = 1;
    blasBuildInfo.pGeometries = &blasGeometry;
    blasBuildInfo.scratchData.deviceAddress = rtBlasScratchAddress_;
    blasBuildInfo.dstAccelerationStructure = rtBlas_;

    VkAccelerationStructureBuildRangeInfoKHR blasRange{};
    blasRange.primitiveCount = triangleCount;
    const VkAccelerationStructureBuildRangeInfoKHR* blasRangePointer =
        &blasRange;
    cmdBuildAccelerationStructures_(
        commandBuffer,
        1,
        &blasBuildInfo,
        &blasRangePointer
    );

    VkMemoryBarrier blasBarrier{};
    blasBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    blasBarrier.srcAccessMask =
        VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
    blasBarrier.dstAccessMask =
        VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    vkCmdPipelineBarrier(
        commandBuffer,
        VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
        VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
        0,
        1,
        &blasBarrier,
        0,
        nullptr,
        0,
        nullptr
    );

    VkAccelerationStructureGeometryInstancesDataKHR instances{};
    instances.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    instances.arrayOfPointers = VK_FALSE;
    instances.data.deviceAddress = rtAsInstanceAddress_;

    VkAccelerationStructureGeometryKHR tlasGeometry{};
    tlasGeometry.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    tlasGeometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    tlasGeometry.geometry.instances = instances;

    VkAccelerationStructureBuildGeometryInfoKHR tlasBuildInfo{};
    tlasBuildInfo.sType =
        VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    tlasBuildInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    tlasBuildInfo.flags =
        VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    tlasBuildInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    tlasBuildInfo.geometryCount = 1;
    tlasBuildInfo.pGeometries = &tlasGeometry;
    tlasBuildInfo.scratchData.deviceAddress = rtTlasScratchAddress_;
    tlasBuildInfo.dstAccelerationStructure = rtTlas_;

    VkAccelerationStructureBuildRangeInfoKHR tlasRange{};
    tlasRange.primitiveCount = 1;
    const VkAccelerationStructureBuildRangeInfoKHR* tlasRangePointer =
        &tlasRange;
    cmdBuildAccelerationStructures_(
        commandBuffer,
        1,
        &tlasBuildInfo,
        &tlasRangePointer
    );

    VkMemoryBarrier tlasBarrier{};
    tlasBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    tlasBarrier.srcAccessMask =
        VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
    tlasBarrier.dstAccessMask =
        VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    vkCmdPipelineBarrier(
        commandBuffer,
        VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
        0,
        1,
        &tlasBarrier,
        0,
        nullptr,
        0,
        nullptr
    );
}

void Engine::Impl::writeRayTracingTlasDescriptor(){
    if(rtSceneSet_ == VK_NULL_HANDLE || rtTlas_ == VK_NULL_HANDLE){
        return;
    }
    VkWriteDescriptorSetAccelerationStructureKHR accelerationInfo{};
    accelerationInfo.sType =
        VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR;
    accelerationInfo.accelerationStructureCount = 1;
    accelerationInfo.pAccelerationStructures = &rtTlas_;

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = rtSceneSet_;
    write.dstBinding = 3;
    write.descriptorCount = 1;
    write.descriptorType =
        VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    write.pNext = &accelerationInfo;
    vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
}

void Engine::Impl::destroyRayTracingResources(){
    for(VkPipeline pipeline : rtShaderPipelines_){
        if(pipeline != VK_NULL_HANDLE){
            vkDestroyPipeline(device_, pipeline, nullptr);
        }
    }
    rtShaderPipelines_.clear();

    if(rtPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, rtPipeline_, nullptr);
        rtPipeline_ = VK_NULL_HANDLE;
    }

    if(rtHardwarePipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, rtHardwarePipeline_, nullptr);
        rtHardwarePipeline_ = VK_NULL_HANDLE;
    }

    destroyHardwareRayTracingResources();

    if(rtCompositePipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, rtCompositePipeline_, nullptr);
        rtCompositePipeline_ = VK_NULL_HANDLE;
    }

    if(rtPipelineLayout_ != VK_NULL_HANDLE){
        vkDestroyPipelineLayout(device_, rtPipelineLayout_, nullptr);
        rtPipelineLayout_ = VK_NULL_HANDLE;
    }

    if(rtCompositePipelineLayout_ != VK_NULL_HANDLE){
        vkDestroyPipelineLayout(device_, rtCompositePipelineLayout_, nullptr);
        rtCompositePipelineLayout_ = VK_NULL_HANDLE;
    }

    if(rtScenePool_ != VK_NULL_HANDLE){
        vkDestroyDescriptorPool(device_, rtScenePool_, nullptr);
        rtScenePool_ = VK_NULL_HANDLE;
    }

    if(rtSceneSetLayout_ != VK_NULL_HANDLE){
        vkDestroyDescriptorSetLayout(device_, rtSceneSetLayout_, nullptr);
        rtSceneSetLayout_ = VK_NULL_HANDLE;
    }

    if(rtCompositePool_ != VK_NULL_HANDLE){
        vkDestroyDescriptorPool(device_, rtCompositePool_, nullptr);
        rtCompositePool_ = VK_NULL_HANDLE;
    }

    if(rtCompositeSetLayout_ != VK_NULL_HANDLE){
        vkDestroyDescriptorSetLayout(device_, rtCompositeSetLayout_, nullptr);
        rtCompositeSetLayout_ = VK_NULL_HANDLE;
    }

    if(rtTriangleMapped_ != nullptr){
        vkUnmapMemory(device_, rtTriangleMemory_);
        rtTriangleMapped_ = nullptr;
    }

    if(rtTriangleBuffer_ != VK_NULL_HANDLE){
        vkDestroyBuffer(device_, rtTriangleBuffer_, nullptr);
        rtTriangleBuffer_ = VK_NULL_HANDLE;
    }

    if(rtTriangleMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, rtTriangleMemory_, nullptr);
        rtTriangleMemory_ = VK_NULL_HANDLE;
    }

    if(rtMaterialMapped_ != nullptr){
        vkUnmapMemory(device_, rtMaterialMemory_);
        rtMaterialMapped_ = nullptr;
    }

    if(rtMaterialBuffer_ != VK_NULL_HANDLE){
        vkDestroyBuffer(device_, rtMaterialBuffer_, nullptr);
        rtMaterialBuffer_ = VK_NULL_HANDLE;
    }

    if(rtMaterialMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, rtMaterialMemory_, nullptr);
        rtMaterialMemory_ = VK_NULL_HANDLE;
    }

    if(rtImageView_ != VK_NULL_HANDLE){
        vkDestroyImageView(device_, rtImageView_, nullptr);
        rtImageView_ = VK_NULL_HANDLE;
    }

    if(rtImage_ != VK_NULL_HANDLE){
        vkDestroyImage(device_, rtImage_, nullptr);
        rtImage_ = VK_NULL_HANDLE;
    }

    if(rtImageMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, rtImageMemory_, nullptr);
        rtImageMemory_ = VK_NULL_HANDLE;
    }
}

void Engine::Impl::buildRayTracingScene(const std::vector<RenderItem>& items){
    std::vector<RtTriangle> triangles;
    std::vector<RtMaterial> materials;
    bool descriptorsChanged = false;

    for(const RenderItem& item : items){
        MeshProp* meshProp = dynamic_cast<MeshProp*>(item.object);

        if(meshProp == nullptr || item.gpuMesh == nullptr){
            continue;
        }

        const Mesh& mesh = meshProp->mesh;
        const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(item.model)));
        const bool itemSkinned =
            item.skinned &&
            !item.skinPalette.empty() &&
            mesh.influenceOffsets.size() == mesh.vertices.size() + 1;

        const size_t subMeshCount = mesh.subMeshes.empty() ? 1 : mesh.subMeshes.size();

        for(size_t subMeshIndex = 0; subMeshIndex < subMeshCount; ++subMeshIndex){
            const SubMesh subMesh = mesh.subMeshes.empty()
                ? SubMesh{0, mesh.faces.size(), 0}
                : mesh.subMeshes[subMeshIndex];
            const GpuSubMesh& gpuSubMesh = item.gpuMesh->subMeshes[
                std::min(subMeshIndex, item.gpuMesh->subMeshes.size() - 1)
            ];

            RtMaterial material{};
            material.baseColor = gpuSubMesh.baseColor;
            material.reflectionColor = glm::vec4(gpuSubMesh.reflectionColor, 1.0f);
            material.params = glm::vec4(
                gpuSubMesh.metallic,
                gpuSubMesh.roughness,
                gpuSubMesh.baseColor.a,
                gpuSubMesh.normalScale
            );
            material.optical = glm::vec4(gpuSubMesh.ior, 0.0f, 0.0f, 0.0f);
            material.textures = glm::ivec4(
                static_cast<int>(gpuSubMesh.albedoIndex),
                static_cast<int>(gpuSubMesh.normalIndex),
                static_cast<int>(gpuSubMesh.ormIndex),
                0
            );

            const int materialIndex = static_cast<int>(materials.size());
            materials.push_back(material);

            const size_t faceEnd = std::min(subMesh.firstFace + subMesh.faceCount, mesh.faces.size());

            for(size_t faceIndex = subMesh.firstFace; faceIndex < faceEnd; ++faceIndex){
                const Face& face = mesh.faces[faceIndex];

                if(face.v1 >= mesh.vertices.size() ||
                   face.v2 >= mesh.vertices.size() ||
                   face.v3 >= mesh.vertices.size()){
                    continue;
                }

                RtTriangle triangle{};
                const uint32_t indices[3] = {
                    static_cast<uint32_t>(face.v1),
                    static_cast<uint32_t>(face.v2),
                    static_cast<uint32_t>(face.v3)
                };

                glm::vec3 positions[3];
                glm::vec3 normals[3];
                glm::vec2 uvs[3];
                glm::mat4 cornerSkinMatrices[3] = {
                    glm::mat4(1.0f),
                    glm::mat4(1.0f),
                    glm::mat4(1.0f)
                };

                for(int corner = 0; corner < 3; ++corner){
                    const size_t vertexIndex = indices[corner];
                    const Vec3& position = mesh.vertices[vertexIndex];
                    glm::vec3 modelPosition(
                        static_cast<float>(position.x),
                        static_cast<float>(position.y),
                        static_cast<float>(position.z)
                    );

                    if(itemSkinned){
                        glm::mat4 skinMatrix(0.0f);
                        const uint32_t first = mesh.influenceOffsets[vertexIndex];
                        const uint32_t end = mesh.influenceOffsets[vertexIndex + 1];

                        for(uint32_t influenceIndex = first;
                            influenceIndex < end && influenceIndex < mesh.influences.size();
                            ++influenceIndex){
                            const VertexInfluence& influence = mesh.influences[influenceIndex];

                            if(influence.bone < item.skinPalette.size()){
                                skinMatrix += item.skinPalette[influence.bone] * influence.weight;
                            }
                        }

                        cornerSkinMatrices[corner] = skinMatrix;
                        modelPosition = glm::vec3(skinMatrix * glm::vec4(modelPosition, 1.0f));
                    }

                    const glm::vec3 worldPosition = glm::vec3(item.model * glm::vec4(modelPosition, 1.0f));
                    positions[corner] = worldPosition;

                    if(mesh.normals.has_value() && vertexIndex < mesh.normals->size()){
                        const Vec3& normal = (*mesh.normals)[vertexIndex];
                        glm::vec3 modelNormal(
                            static_cast<float>(normal.x),
                            static_cast<float>(normal.y),
                            static_cast<float>(normal.z)
                        );

                        if(itemSkinned){
                            modelNormal = glm::mat3(cornerSkinMatrices[corner]) * modelNormal;
                        }

                        const glm::vec3 transformedNormal = normalMatrix * modelNormal;
                        normals[corner] = glm::dot(transformedNormal, transformedNormal) > 1.0e-12f
                            ? glm::normalize(transformedNormal)
                            : glm::vec3(0.0f, 1.0f, 0.0f);
                    }else{
                        normals[corner] = glm::vec3(0.0f, 1.0f, 0.0f);
                    }

                    if(mesh.texCoords.has_value() && vertexIndex < mesh.texCoords->size()){
                        const Vec2& uv = (*mesh.texCoords)[vertexIndex];
                        uvs[corner] = glm::vec2(
                            static_cast<float>(uv.x),
                            static_cast<float>(uv.y)
                        );
                    }else{
                        uvs[corner] = glm::vec2(0.0f);
                    }
                }

                if(!mesh.normals.has_value()){
                    const glm::vec3 faceNormal = glm::normalize(glm::cross(
                        positions[1] - positions[0],
                        positions[2] - positions[0]
                    ));
                    normals[0] = faceNormal;
                    normals[1] = faceNormal;
                    normals[2] = faceNormal;
                }

                triangle.p0 = glm::vec4(positions[0], 1.0f);
                triangle.p1 = glm::vec4(positions[1], 1.0f);
                triangle.p2 = glm::vec4(positions[2], 1.0f);
                triangle.n0 = glm::vec4(normals[0], 0.0f);
                triangle.n1 = glm::vec4(normals[1], 0.0f);
                triangle.n2 = glm::vec4(normals[2], 0.0f);
                triangle.uv0 = glm::vec4(uvs[0], 0.0f, 0.0f);
                triangle.uv1 = glm::vec4(uvs[1], 0.0f, 0.0f);
                triangle.uv2 = glm::vec4(uvs[2], 0.0f, 0.0f);
                triangle.material = glm::ivec4(materialIndex, 0, 0, 0);
                triangles.push_back(triangle);
            }
        }
    }

    if(triangles.empty()){
        triangles.push_back(RtTriangle{});
        materials.push_back(RtMaterial{});
    }

    if(materials.empty()){
        materials.push_back(RtMaterial{});
    }

    rtTriangleCount_ = static_cast<int>(triangles.size());
    rtMaterialCount_ = static_cast<int>(materials.size());

    const VkDeviceSize triangleBytes =
        sizeof(RtTriangle) * static_cast<VkDeviceSize>(triangles.size());
    const VkDeviceSize materialBytes =
        sizeof(RtMaterial) * static_cast<VkDeviceSize>(materials.size());

    if(triangleBytes > rtTriangleBufferSize_){
        if(rtTriangleMapped_ != nullptr){
            vkUnmapMemory(device_, rtTriangleMemory_);
            rtTriangleMapped_ = nullptr;
        }

        if(rtTriangleBuffer_ != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, rtTriangleBuffer_, nullptr);
            rtTriangleBuffer_ = VK_NULL_HANDLE;
        }

        if(rtTriangleMemory_ != VK_NULL_HANDLE){
            vkFreeMemory(device_, rtTriangleMemory_, nullptr);
            rtTriangleMemory_ = VK_NULL_HANDLE;
        }

        rtTriangleBufferSize_ = triangleBytes;
        descriptorsChanged = true;
        createBuffer(
            rtTriangleBufferSize_,
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            rtTriangleBuffer_,
            rtTriangleMemory_
        );
        checkVk(
            vkMapMemory(device_, rtTriangleMemory_, 0, rtTriangleBufferSize_, 0, &rtTriangleMapped_),
            "vkMapMemory(RT triangles)"
        );
    }

    if(materialBytes > rtMaterialBufferSize_){
        if(rtMaterialMapped_ != nullptr){
            vkUnmapMemory(device_, rtMaterialMemory_);
            rtMaterialMapped_ = nullptr;
        }

        if(rtMaterialBuffer_ != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, rtMaterialBuffer_, nullptr);
            rtMaterialBuffer_ = VK_NULL_HANDLE;
        }

        if(rtMaterialMemory_ != VK_NULL_HANDLE){
            vkFreeMemory(device_, rtMaterialMemory_, nullptr);
            rtMaterialMemory_ = VK_NULL_HANDLE;
        }

        rtMaterialBufferSize_ = materialBytes;
        descriptorsChanged = true;
        createBuffer(
            rtMaterialBufferSize_,
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            rtMaterialBuffer_,
            rtMaterialMemory_
        );
        checkVk(
            vkMapMemory(device_, rtMaterialMemory_, 0, rtMaterialBufferSize_, 0, &rtMaterialMapped_),
            "vkMapMemory(RT materials)"
        );
    }

    std::memcpy(rtTriangleMapped_, triangles.data(), static_cast<size_t>(triangleBytes));
    std::memcpy(rtMaterialMapped_, materials.data(), static_cast<size_t>(materialBytes));

    if(hardwareRayTracingAvailable_ &&
       rtHardwarePipeline_ != VK_NULL_HANDLE){
        updateRayTracingBlas(triangles);
    }

    if(!descriptorsChanged){
        return;
    }

    VkDescriptorBufferInfo triangleInfo{};
    triangleInfo.buffer = rtTriangleBuffer_;
    triangleInfo.offset = 0;
    triangleInfo.range = rtTriangleBufferSize_;

    VkDescriptorBufferInfo materialInfo{};
    materialInfo.buffer = rtMaterialBuffer_;
    materialInfo.offset = 0;
    materialInfo.range = rtMaterialBufferSize_;

    VkWriteDescriptorSet writes[2]{};
    writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[0].dstSet = rtSceneSet_;
    writes[0].dstBinding = 0;
    writes[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[0].descriptorCount = 1;
    writes[0].pBufferInfo = &triangleInfo;
    writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[1].dstSet = rtSceneSet_;
    writes[1].dstBinding = 1;
    writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[1].descriptorCount = 1;
    writes[1].pBufferInfo = &materialInfo;
    vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
}

void Engine::Impl::recordRayTracingCommandBuffer(
    VkCommandBuffer commandBuffer,
    uint32_t imageIndex,
    const std::vector<CameraView>& cameras,
    const std::vector<UiRect>& uiRects,
    bool previousColorIsPresent
){
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    checkVk(vkBeginCommandBuffer(commandBuffer, &beginInfo), "vkBeginCommandBuffer(RT)");

    if(hardwareRayTracingAvailable_ &&
       rtHardwarePipeline_ != VK_NULL_HANDLE){
        recordAccelerationStructureBuilds(commandBuffer);
    }

    const auto transitionColorToAttachment = [&](VkImageLayout oldLayout){
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = oldLayout;
        barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = swapchainImages_[imageIndex];
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.layerCount = 1;
        barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        vkCmdPipelineBarrier(
            commandBuffer,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            0,
            0,
            nullptr,
            0,
            nullptr,
            1,
            &barrier
        );
    };

    // The raster/clear command buffer has already cleared the target image.
    // Only the layout differs depending on whether it ended with the OIT
    // composite pass (PRESENT) or with the clear-only render pass
    // (COLOR_ATTACHMENT_OPTIMAL).
    transitionColorToAttachment(
        previousColorIsPresent
            ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
            : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
    );

    const VkExtent2D extent = swapchainExtent_;

    for(std::size_t cameraIndex = 0; cameraIndex < cameras.size(); ++cameraIndex){
        const CameraView& cameraView = cameras[cameraIndex];

        VkImageMemoryBarrier inputBarrier{};
        inputBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        inputBarrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        inputBarrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        inputBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        inputBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        inputBarrier.image = rtImage_;
        inputBarrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        inputBarrier.subresourceRange.levelCount = 1;
        inputBarrier.subresourceRange.layerCount = 1;
        inputBarrier.dstAccessMask = cameraView.hidden
            ? VK_ACCESS_TRANSFER_WRITE_BIT
            : VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(
            commandBuffer,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            cameraView.hidden
                ? VK_PIPELINE_STAGE_TRANSFER_BIT
                : VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            0,
            0,
            nullptr,
            0,
            nullptr,
            1,
            &inputBarrier
        );

        bool shaderEnvironmentBaked = false;
        if(cameraView.hidden){
            // A hidden ray-traced camera still emits its image, but that image
            // must be fully transparent instead of tracing the scene.
            VkClearColorValue transparent{};
            transparent.float32[0] = 0.0f;
            transparent.float32[1] = 0.0f;
            transparent.float32[2] = 0.0f;
            transparent.float32[3] = 0.0f;
            VkImageSubresourceRange clearRange{};
            clearRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            clearRange.baseMipLevel = 0;
            clearRange.levelCount = 1;
            clearRange.baseArrayLayer = 0;
            clearRange.layerCount = 1;
            vkCmdClearColorImage(
                commandBuffer,
                rtImage_,
                VK_IMAGE_LAYOUT_GENERAL,
                &transparent,
                1,
                &clearRange
            );
        }else{
            const GpuSkyboxResource* skyboxResource = findSkyboxResource(
                cameraView.camera.skyboxMode,
                cameraView.camera.skybox
            );
            int rtSkyboxMode = 0;
            VkDescriptorSet environmentSet = skyboxFallbackEnvSet_;
            if(cameraView.camera.skyboxMode == SkyboxMode::Cubemap &&
               skyboxResource != nullptr &&
               skyboxResource->valid &&
               skyboxResource->descriptorSet != VK_NULL_HANDLE){
                rtSkyboxMode = 1;
                environmentSet = skyboxResource->descriptorSet;
            }else if(cameraView.camera.skyboxMode == SkyboxMode::Shader &&
                     skyboxResource != nullptr &&
                     skyboxResource->valid &&
                     skyboxResource->shaderLayerPipeline != VK_NULL_HANDLE &&
                     skyboxNoImageLayout_ != VK_NULL_HANDLE &&
                     imageToolRenderPass_ != VK_NULL_HANDLE &&
                     skyboxBakedEnvSet_ != VK_NULL_HANDLE &&
                     skyboxEnvBakeFramebuffers_[0] != VK_NULL_HANDLE){
                recordSkyboxEnvironmentBake(
                    commandBuffer,
                    cameraView,
                    *skyboxResource
                );
                rtSkyboxMode = 1;
                environmentSet = skyboxBakedEnvSet_;
                shaderEnvironmentBaked = true;
            }

            const VkPipeline rtPipeline =
                cameraView.rayTracingPipeline != VK_NULL_HANDLE
                    ? cameraView.rayTracingPipeline
                    : rtPipeline_;
            vkCmdBindPipeline(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_COMPUTE,
                rtPipeline
            );

            const VkDescriptorSet sets[] = {
                descriptorSets_[currentFrame_],
                rtSceneSet_,
                environmentSet
            };

            const uint32_t dynamicOffset = static_cast<uint32_t>(
                cameraUniformStride_ * cameraView.uniformIndex
            );
            vkCmdBindDescriptorSets(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_COMPUTE,
                rtPipelineLayout_,
                0,
                3,
                sets,
                1,
                &dynamicOffset
            );

            RtPushConstants pushConstants{};
            const int supersampling = std::max(
                cameraView.camera.rayTracingSupersampling,
                1
            );
            pushConstants.counts = glm::ivec4(
                rtTriangleCount_,
                rtMaterialCount_,
                supersampling,
                static_cast<int>(rtFrameIndex_++)
            );
            pushConstants.resolution = glm::vec4(
                static_cast<float>(rtExtent_.width),
                static_cast<float>(rtExtent_.height),
                0.0f,
                0.0f
            );
            pushConstants.skyboxMode = glm::ivec4(
                rtSkyboxMode,
                0,
                0,
                0
            );
            pushConstants.clearColor = glm::vec4(
                static_cast<float>(cameraView.camera.clearColor.x),
                static_cast<float>(cameraView.camera.clearColor.y),
                static_cast<float>(cameraView.camera.clearColor.z),
                static_cast<float>(cameraView.camera.clearColor.w)
            );
            vkCmdPushConstants(
                commandBuffer,
                rtPipelineLayout_,
                VK_SHADER_STAGE_COMPUTE_BIT,
                0,
                sizeof(RtPushConstants),
                &pushConstants
            );
            vkCmdDispatch(
                commandBuffer,
                (rtExtent_.width + 7) / 8,
                (rtExtent_.height + 7) / 8,
                1
            );
        }

        VkImageMemoryBarrier resultBarrier{};
        resultBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        resultBarrier.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        resultBarrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        resultBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        resultBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        resultBarrier.image = rtImage_;
        resultBarrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        resultBarrier.subresourceRange.levelCount = 1;
        resultBarrier.subresourceRange.layerCount = 1;
        resultBarrier.srcAccessMask = cameraView.hidden
            ? VK_ACCESS_TRANSFER_WRITE_BIT
            : VK_ACCESS_SHADER_WRITE_BIT;
        resultBarrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(
            commandBuffer,
            cameraView.hidden
                ? VK_PIPELINE_STAGE_TRANSFER_BIT
                : VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            0,
            0,
            nullptr,
            0,
            nullptr,
            1,
            &resultBarrier
        );

        if(shaderEnvironmentBaked){
            for(const GpuTexture& face : skyboxEnvBakeFaces_){
                if(face.image == VK_NULL_HANDLE){
                    continue;
                }
                VkImageMemoryBarrier environmentBarrier{};
                environmentBarrier.sType =
                    VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                environmentBarrier.oldLayout =
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                environmentBarrier.newLayout =
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                environmentBarrier.srcQueueFamilyIndex =
                    VK_QUEUE_FAMILY_IGNORED;
                environmentBarrier.dstQueueFamilyIndex =
                    VK_QUEUE_FAMILY_IGNORED;
                environmentBarrier.image = face.image;
                environmentBarrier.subresourceRange.aspectMask =
                    VK_IMAGE_ASPECT_COLOR_BIT;
                environmentBarrier.subresourceRange.baseMipLevel = 0;
                environmentBarrier.subresourceRange.levelCount = 1;
                environmentBarrier.subresourceRange.baseArrayLayer = 0;
                environmentBarrier.subresourceRange.layerCount = 1;
                environmentBarrier.srcAccessMask =
                    VK_ACCESS_SHADER_READ_BIT;
                environmentBarrier.dstAccessMask =
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                vkCmdPipelineBarrier(
                    commandBuffer,
                    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    0,
                    0,
                    nullptr,
                    0,
                    nullptr,
                    1,
                    &environmentBarrier
                );
            }
        }

        VkRenderPassBeginInfo renderPassInfo{};
        renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        renderPassInfo.renderPass = oitCompositeRenderPass_;
        renderPassInfo.framebuffer = framebuffers_[imageIndex];
        renderPassInfo.renderArea.offset = {0, 0};
        renderPassInfo.renderArea.extent = extent;
        renderPassInfo.clearValueCount = 0;
        renderPassInfo.pClearValues = nullptr;
        vkCmdBeginRenderPass(
            commandBuffer,
            &renderPassInfo,
            VK_SUBPASS_CONTENTS_INLINE
        );

        const glm::vec4 normalizedViewport = cameraView.viewport;
        const int width = static_cast<int>(extent.width);
        const int height = static_cast<int>(extent.height);
        const int rectX = std::clamp(
            static_cast<int>(std::lround(normalizedViewport.x * width)),
            0,
            width
        );
        const int rectY = std::clamp(
            static_cast<int>(std::lround(normalizedViewport.y * height)),
            0,
            height
        );
        const int rectWidth = std::clamp(
            static_cast<int>(std::lround(normalizedViewport.z * width)),
            0,
            width - rectX
        );
        const int rectHeight = std::clamp(
            static_cast<int>(std::lround(normalizedViewport.w * height)),
            0,
            height - rectY
        );

        VkViewport viewport{};
        viewport.x = static_cast<float>(rectX);
        viewport.y = static_cast<float>(rectY);
        viewport.width = static_cast<float>(rectWidth);
        viewport.height = static_cast<float>(rectHeight);
        viewport.maxDepth = 1.0f;
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

        VkRect2D scissor{};
        scissor.offset = {rectX, rectY};
        scissor.extent = {
            static_cast<uint32_t>(rectWidth),
            static_cast<uint32_t>(rectHeight)
        };
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            rtCompositePipeline_
        );
        vkCmdBindDescriptorSets(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            rtCompositePipelineLayout_,
            0,
            1,
            &rtCompositeSet_,
            0,
            nullptr
        );
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);

        if(cameraIndex + 1 == cameras.size()){
            drawUiRects(commandBuffer, uiRects);
            if(uiOverlay_){
                uiOverlay_(commandBuffer);
            }
        }

        vkCmdEndRenderPass(commandBuffer);

        if(cameraIndex + 1 < cameras.size()){
            transitionColorToAttachment(VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        }
    }

    checkVk(vkEndCommandBuffer(commandBuffer), "vkEndCommandBuffer(RT)");
}

void Engine::Impl::destroyOitResources(){
    destroyParticle3DBuffers();

    if(particle3DAdditivePipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, particle3DAdditivePipeline_, nullptr);
        particle3DAdditivePipeline_ = VK_NULL_HANDLE;
    }
    if(particle3DPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, particle3DPipeline_, nullptr);
        particle3DPipeline_ = VK_NULL_HANDLE;
    }
    if(particle3DPipelineLayout_ != VK_NULL_HANDLE){
        vkDestroyPipelineLayout(device_, particle3DPipelineLayout_, nullptr);
        particle3DPipelineLayout_ = VK_NULL_HANDLE;
    }

    for(auto& entry : videoTextures_){
        destroyGpuTexture(entry.second.texture);
    }
    videoTextures_.clear();
    for(auto& entry : textTextureCache_){
        destroyGpuTexture(entry.second.texture);
    }
    textTextureCache_.clear();

    if(uiAdditivePipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, uiAdditivePipeline_, nullptr);
        uiAdditivePipeline_ = VK_NULL_HANDLE;
    }

    if(uiPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, uiPipeline_, nullptr);
        uiPipeline_ = VK_NULL_HANDLE;
    }

    if(uiPipelineLayout_ != VK_NULL_HANDLE){
        vkDestroyPipelineLayout(device_, uiPipelineLayout_, nullptr);
        uiPipelineLayout_ = VK_NULL_HANDLE;
    }

    if(uiTexturePool_ != VK_NULL_HANDLE){
        vkDestroyDescriptorPool(device_, uiTexturePool_, nullptr);
        uiTexturePool_ = VK_NULL_HANDLE;
    }

    if(uiTextureSetLayout_ != VK_NULL_HANDLE){
        vkDestroyDescriptorSetLayout(device_, uiTextureSetLayout_, nullptr);
        uiTextureSetLayout_ = VK_NULL_HANDLE;
    }

    uiTextureSets_.clear();
    uiTextureViews_.clear();
    uiWhiteTextureSet_ = VK_NULL_HANDLE;

    if(oitPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, oitPipeline_, nullptr);
        oitPipeline_ = VK_NULL_HANDLE;
    }

    if(oitSkinPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, oitSkinPipeline_, nullptr);
        oitSkinPipeline_ = VK_NULL_HANDLE;
    }

    if(oitCompositePipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, oitCompositePipeline_, nullptr);
        oitCompositePipeline_ = VK_NULL_HANDLE;
    }

    if(oitCompositePipelineLayout_ != VK_NULL_HANDLE){
        vkDestroyPipelineLayout(device_, oitCompositePipelineLayout_, nullptr);
        oitCompositePipelineLayout_ = VK_NULL_HANDLE;
    }

    if(oitCompositePool_ != VK_NULL_HANDLE){
        vkDestroyDescriptorPool(device_, oitCompositePool_, nullptr);
        oitCompositePool_ = VK_NULL_HANDLE;
    }

    if(oitCompositeSetLayout_ != VK_NULL_HANDLE){
        vkDestroyDescriptorSetLayout(device_, oitCompositeSetLayout_, nullptr);
        oitCompositeSetLayout_ = VK_NULL_HANDLE;
    }

    if(oitFramebuffer_ != VK_NULL_HANDLE){
        vkDestroyFramebuffer(device_, oitFramebuffer_, nullptr);
        oitFramebuffer_ = VK_NULL_HANDLE;
    }

    if(oitAccumView_ != VK_NULL_HANDLE){
        vkDestroyImageView(device_, oitAccumView_, nullptr);
        oitAccumView_ = VK_NULL_HANDLE;
    }

    if(oitAccumImage_ != VK_NULL_HANDLE){
        vkDestroyImage(device_, oitAccumImage_, nullptr);
        oitAccumImage_ = VK_NULL_HANDLE;
    }

    if(oitAccumMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, oitAccumMemory_, nullptr);
        oitAccumMemory_ = VK_NULL_HANDLE;
    }

    if(oitRevealView_ != VK_NULL_HANDLE){
        vkDestroyImageView(device_, oitRevealView_, nullptr);
        oitRevealView_ = VK_NULL_HANDLE;
    }

    if(oitRevealImage_ != VK_NULL_HANDLE){
        vkDestroyImage(device_, oitRevealImage_, nullptr);
        oitRevealImage_ = VK_NULL_HANDLE;
    }

    if(oitRevealMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, oitRevealMemory_, nullptr);
        oitRevealMemory_ = VK_NULL_HANDLE;
    }

    if(oitFramebuffer_ != VK_NULL_HANDLE){
        vkDestroyFramebuffer(device_, oitFramebuffer_, nullptr);
        oitFramebuffer_ = VK_NULL_HANDLE;
    }

    if(oitRenderPass_ != VK_NULL_HANDLE){
        vkDestroyRenderPass(device_, oitRenderPass_, nullptr);
        oitRenderPass_ = VK_NULL_HANDLE;
    }

    if(oitCompositeRenderPass_ != VK_NULL_HANDLE){
        vkDestroyRenderPass(device_, oitCompositeRenderPass_, nullptr);
        oitCompositeRenderPass_ = VK_NULL_HANDLE;
    }
}

void Engine::Impl::recordOitPass(
    VkCommandBuffer commandBuffer,
    const std::vector<RenderItem>& items,
    uint32_t cameraIndex,
    const glm::vec4& viewportRect
){
    VkClearValue clearValues[3]{};
    clearValues[0].color.float32[0] = 0.0f;
    clearValues[0].color.float32[1] = 0.0f;
    clearValues[0].color.float32[2] = 0.0f;
    clearValues[0].color.float32[3] = 0.0f;
    clearValues[1].color.float32[0] = 1.0f;
    clearValues[2].depthStencil.depth = 1.0f;

    VkRenderPassBeginInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    renderPassInfo.renderPass = oitRenderPass_;
    renderPassInfo.framebuffer = oitFramebuffer_;
    renderPassInfo.renderArea.offset = {0, 0};
    renderPassInfo.renderArea.extent = swapchainExtent_;
    renderPassInfo.clearValueCount = 3;
    renderPassInfo.pClearValues = clearValues;

    vkCmdBeginRenderPass(commandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport viewport{};
    VkRect2D scissor{};
    const int oitSwapWidth = static_cast<int>(swapchainExtent_.width);
    const int oitSwapHeight = static_cast<int>(swapchainExtent_.height);
    const int oitX = std::clamp(
        static_cast<int>(std::lround(viewportRect.x * oitSwapWidth)), 0, oitSwapWidth
    );
    const int oitY = std::clamp(
        static_cast<int>(std::lround(viewportRect.y * oitSwapHeight)), 0, oitSwapHeight
    );
    const int oitWidth = std::clamp(
        static_cast<int>(std::lround(viewportRect.z * oitSwapWidth)), 0, oitSwapWidth - oitX
    );
    const int oitHeight = std::clamp(
        static_cast<int>(std::lround(viewportRect.w * oitSwapHeight)), 0, oitSwapHeight - oitY
    );
    viewport.x = static_cast<float>(oitX);
    viewport.y = static_cast<float>(oitY);
    viewport.width = static_cast<float>(oitWidth);
    viewport.height = static_cast<float>(oitHeight);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

    scissor.offset = {oitX, oitY};
    scissor.extent = {
        static_cast<uint32_t>(oitWidth),
        static_cast<uint32_t>(oitHeight)
    };
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

    const uint32_t dynamicOffset = static_cast<uint32_t>(cameraUniformStride_ * cameraIndex);
    vkCmdBindDescriptorSets(
        commandBuffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        pipelineLayout_,
        0,
        1,
        &descriptorSets_[currentFrame_],
        1,
        &dynamicOffset
    );

    for(const RenderItem& item : items){
        if(item.gpuMesh == nullptr){
            continue;
        }

        const bool useSkin =
            item.skinned &&
            item.skinSet != VK_NULL_HANDLE &&
            oitSkinPipeline_ != VK_NULL_HANDLE;
        const VkPipeline pipeline = useSkin ? oitSkinPipeline_ : oitPipeline_;

        if(pipeline == VK_NULL_HANDLE){
            continue;
        }

        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        const VkPipelineLayout drawLayout = useSkin ? skinnedPipelineLayout_ : pipelineLayout_;

        if(useSkin){
            vkCmdBindDescriptorSets(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                skinnedPipelineLayout_,
                1,
                1,
                &item.skinSet,
                0,
                nullptr
            );
            const VkBuffer vertexBuffers[] = {
                item.gpuMesh->vertexBuffer,
                item.gpuMesh->rangeBuffer
            };
            const VkDeviceSize offsets[] = {0, 0};
            vkCmdBindVertexBuffers(commandBuffer, 0, 2, vertexBuffers, offsets);
        }else{
            const VkBuffer vertexBuffers[] = {item.gpuMesh->vertexBuffer};
            const VkDeviceSize offsets[] = {0};
            vkCmdBindVertexBuffers(commandBuffer, 0, 1, vertexBuffers, offsets);
        }

        vkCmdBindIndexBuffer(
            commandBuffer,
            item.gpuMesh->indexBuffer,
            0,
            VK_INDEX_TYPE_UINT32
        );

        for(const GpuSubMesh& subMesh : item.gpuMesh->subMeshes){
            if(!subMesh.transparent || subMesh.indexCount == 0){
                continue;
            }

            PushConstants pushConstants{};
            pushConstants.model = item.model;
            pushConstants.color = subMesh.baseColor;
            pushConstants.material = glm::ivec4(
                static_cast<int>(subMesh.albedoIndex),
                static_cast<int>(subMesh.normalIndex),
                static_cast<int>(subMesh.ormIndex),
                0
            );
            pushConstants.materialParams = glm::vec4(
                subMesh.metallic,
                subMesh.roughness,
                subMesh.normalScale,
                subMesh.alphaCutoff
            );
            pushConstants.reflectionColor = glm::vec4(subMesh.reflectionColor, 1.0f);

            vkCmdPushConstants(
                commandBuffer,
                drawLayout,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0,
                sizeof(PushConstants),
                &pushConstants
            );

            vkCmdDrawIndexed(
                commandBuffer,
                subMesh.indexCount,
                1,
                subMesh.firstIndex,
                0,
                0
            );
        }
    }

    vkCmdEndRenderPass(commandBuffer);
}

void Engine::Impl::recordOitComposite(
    VkCommandBuffer commandBuffer,
    uint32_t imageIndex,
    const std::vector<UiRect>& uiRects,
    bool drawOit,
    bool drawUi,
    bool clearColor
){
    VkClearValue clearValue{};
    clearValue.depthStencil.depth = 1.0f;

    VkRenderPassBeginInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    renderPassInfo.renderPass = oitCompositeRenderPass_;
    renderPassInfo.framebuffer = framebuffers_[imageIndex];
    renderPassInfo.renderArea.offset = {0, 0};
    renderPassInfo.renderArea.extent = swapchainExtent_;
    renderPassInfo.clearValueCount = 1;
    renderPassInfo.pClearValues = &clearValue;

    vkCmdBeginRenderPass(commandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport viewport{};
    viewport.width = static_cast<float>(swapchainExtent_.width);
    viewport.height = static_cast<float>(swapchainExtent_.height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.extent = swapchainExtent_;
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

    if(clearColor){
        VkClearAttachment clearAttachment{};
        clearAttachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        clearAttachment.colorAttachment = 0;
        clearAttachment.clearValue.color.float32[0] = 0.0f;
        clearAttachment.clearValue.color.float32[1] = 0.0f;
        clearAttachment.clearValue.color.float32[2] = 0.0f;
        clearAttachment.clearValue.color.float32[3] = 0.0f;

        VkClearRect clearRect{};
        clearRect.rect.offset = {0, 0};
        clearRect.rect.extent = swapchainExtent_;
        clearRect.baseArrayLayer = 0;
        clearRect.layerCount = 1;
        vkCmdClearAttachments(
            commandBuffer,
            1,
            &clearAttachment,
            1,
            &clearRect
        );
    }

    if(drawOit){
        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            oitCompositePipeline_
        );
        vkCmdBindDescriptorSets(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            oitCompositePipelineLayout_,
            0,
            1,
            &oitCompositeSet_,
            0,
            nullptr
        );
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);
    }
    if(drawUi){
        drawUiRects(commandBuffer, uiRects);
        if(uiOverlay_){
            uiOverlay_(commandBuffer);
        }
    }
    vkCmdEndRenderPass(commandBuffer);
}

void Engine::Impl::drawUiRects(
    VkCommandBuffer commandBuffer,
    const std::vector<UiRect>& uiRects
){
    if(uiRects.empty()){
        return;
    }

    VkViewport viewport{};
    viewport.width = static_cast<float>(swapchainExtent_.width);
    viewport.height = static_cast<float>(swapchainExtent_.height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.extent = swapchainExtent_;
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, uiPipeline_);
    bool additiveBound = false;

    for(const UiRect& item : uiRects){
        const bool wantAdditive =
            item.additive && uiAdditivePipeline_ != VK_NULL_HANDLE;
        if(wantAdditive != additiveBound){
            vkCmdBindPipeline(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                wantAdditive ? uiAdditivePipeline_ : uiPipeline_
            );
            additiveBound = wantAdditive;
        }
        if(item.textureSet != VK_NULL_HANDLE){
            vkCmdBindDescriptorSets(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                uiPipelineLayout_,
                0,
                1,
                &item.textureSet,
                0,
                nullptr
            );
        }
        UiPushConstants pushConstants{};
        pushConstants.rect = item.rect;
        pushConstants.color = item.color;
        pushConstants.uv = item.uv;

        vkCmdPushConstants(
            commandBuffer,
            uiPipelineLayout_,
            VK_SHADER_STAGE_VERTEX_BIT,
            0,
            sizeof(UiPushConstants),
            &pushConstants
        );
        vkCmdDraw(commandBuffer, 6, 1, 0, 0);
    }
}

void Engine::Impl::createDepthResources(){
    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = depthFormat_;
    imageInfo.extent.width = swapchainExtent_.width;
    imageInfo.extent.height = swapchainExtent_.height;
    imageInfo.extent.depth = 1;
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    checkVk(vkCreateImage(device_, &imageInfo, nullptr, &depthImage_), "vkCreateImage");

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device_, depthImage_, &requirements);

    VkMemoryAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = findMemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

    checkVk(vkAllocateMemory(device_, &allocateInfo, nullptr, &depthImageMemory_), "vkAllocateMemory");
    checkVk(vkBindImageMemory(device_, depthImage_, depthImageMemory_, 0), "vkBindImageMemory");

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = depthImage_;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = depthFormat_;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    if(hasStencilComponent(depthFormat_)){
        viewInfo.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;

    checkVk(vkCreateImageView(device_, &viewInfo, nullptr, &depthImageView_), "vkCreateImageView");
}

void Engine::Impl::createFramebuffers(){
    framebuffers_.resize(swapchainImageViews_.size(), VK_NULL_HANDLE);

    for(size_t index = 0; index < swapchainImageViews_.size(); ++index){
        const VkImageView attachments[] = {swapchainImageViews_[index], depthImageView_};

        VkFramebufferCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        createInfo.renderPass = renderPass_;
        createInfo.attachmentCount = 2;
        createInfo.pAttachments = attachments;
        createInfo.width = swapchainExtent_.width;
        createInfo.height = swapchainExtent_.height;
        createInfo.layers = 1;

        checkVk(vkCreateFramebuffer(device_, &createInfo, nullptr, &framebuffers_[index]), "vkCreateFramebuffer");
    }
}

void Engine::Impl::createFrameUniformBuffers(){
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physicalDevice_, &properties);

    cameraUniformStride_ = alignUp(
        static_cast<VkDeviceSize>(sizeof(CameraUniform)),
        properties.limits.minUniformBufferOffsetAlignment
    );

    if(cameraUniformCapacity_ == 0){
        cameraUniformCapacity_ = 8;
    }

    const VkDeviceSize bufferSize = cameraUniformStride_ * cameraUniformCapacity_;

    cameraUniformBuffers_.resize(kFramesInFlight, VK_NULL_HANDLE);
    cameraUniformMemories_.resize(kFramesInFlight, VK_NULL_HANDLE);
    cameraUniformMapped_.resize(kFramesInFlight, nullptr);

    for(uint32_t index = 0; index < kFramesInFlight; ++index){
        createBuffer(
            bufferSize,
            VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            cameraUniformBuffers_[index],
            cameraUniformMemories_[index]
        );

        checkVk(
            vkMapMemory(device_, cameraUniformMemories_[index], 0, bufferSize, 0, &cameraUniformMapped_[index]),
            "vkMapMemory"
        );
        std::memset(cameraUniformMapped_[index], 0, static_cast<size_t>(bufferSize));
    }

    const VkDeviceSize lightBufferSize = sizeof(LightUniform);

    lightBuffers_.resize(kFramesInFlight, VK_NULL_HANDLE);
    lightMemories_.resize(kFramesInFlight, VK_NULL_HANDLE);
    lightMapped_.resize(kFramesInFlight, nullptr);

    for(uint32_t index = 0; index < kFramesInFlight; ++index){
        createBuffer(
            lightBufferSize,
            VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            lightBuffers_[index],
            lightMemories_[index]
        );

        checkVk(
            vkMapMemory(device_, lightMemories_[index], 0, lightBufferSize, 0, &lightMapped_[index]),
            "vkMapMemory"
        );
        std::memset(lightMapped_[index], 0, static_cast<size_t>(lightBufferSize));
    }
}

void Engine::Impl::createDescriptorPool(){
    VkDescriptorPoolSize poolSizes[4]{};
    poolSizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    poolSizes[0].descriptorCount = kFramesInFlight;
    poolSizes[1].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    poolSizes[1].descriptorCount = kFramesInFlight;
    poolSizes[2].type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    poolSizes[2].descriptorCount = kMaxTextures * kFramesInFlight * 3;
    poolSizes[3].type = VK_DESCRIPTOR_TYPE_SAMPLER;
    poolSizes[3].descriptorCount = kFramesInFlight;

    VkDescriptorPoolCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    createInfo.poolSizeCount = 4;
    createInfo.pPoolSizes = poolSizes;
    createInfo.maxSets = kFramesInFlight;

    checkVk(vkCreateDescriptorPool(device_, &createInfo, nullptr, &descriptorPool_), "vkCreateDescriptorPool");
}

void Engine::Impl::createDescriptorSets(){
    const std::vector<VkDescriptorSetLayout> layouts(kFramesInFlight, descriptorSetLayout_);

    VkDescriptorSetAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocateInfo.descriptorPool = descriptorPool_;
    allocateInfo.descriptorSetCount = kFramesInFlight;
    allocateInfo.pSetLayouts = layouts.data();

    descriptorSets_.clear();
    descriptorSets_.resize(kFramesInFlight, VK_NULL_HANDLE);
    checkVk(vkAllocateDescriptorSets(device_, &allocateInfo, descriptorSets_.data()), "vkAllocateDescriptorSets");

    for(uint32_t index = 0; index < kFramesInFlight; ++index){
        VkDescriptorBufferInfo cameraBufferInfo{};
        cameraBufferInfo.buffer = cameraUniformBuffers_[index];
        cameraBufferInfo.offset = 0;
        cameraBufferInfo.range = sizeof(CameraUniform);

        VkDescriptorBufferInfo lightBufferInfo{};
        lightBufferInfo.buffer = lightBuffers_[index];
        lightBufferInfo.offset = 0;
        lightBufferInfo.range = sizeof(LightUniform);

        std::array<VkDescriptorImageInfo, kMaxTextures> albedoInfos{};
        std::array<VkDescriptorImageInfo, kMaxTextures> normalInfos{};
        std::array<VkDescriptorImageInfo, kMaxTextures> ormInfos{};
        VkDescriptorImageInfo samplerInfo{};
        samplerInfo.sampler = textureSampler_;

        for(uint32_t textureIndex = 0; textureIndex < kMaxTextures; ++textureIndex){
            const GpuTexture& albedo = albedoTextures_[
                textureIndex < albedoTextures_.size() ? textureIndex : 0
            ];
            const GpuTexture& normal = normalTextures_[
                textureIndex < normalTextures_.size() ? textureIndex : 0
            ];
            const GpuTexture& orm = ormTextures_[
                textureIndex < ormTextures_.size() ? textureIndex : 0
            ];

            albedoInfos[textureIndex].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            albedoInfos[textureIndex].imageView = albedo.view;
            albedoInfos[textureIndex].sampler = VK_NULL_HANDLE;

            normalInfos[textureIndex].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            normalInfos[textureIndex].imageView = normal.view;
            normalInfos[textureIndex].sampler = VK_NULL_HANDLE;

            ormInfos[textureIndex].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            ormInfos[textureIndex].imageView = orm.view;
            ormInfos[textureIndex].sampler = VK_NULL_HANDLE;
        }

        VkWriteDescriptorSet writes[6]{};

        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet = descriptorSets_[index];
        writes[0].dstBinding = 0;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        writes[0].descriptorCount = 1;
        writes[0].pBufferInfo = &cameraBufferInfo;

        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet = descriptorSets_[index];
        writes[1].dstBinding = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[1].descriptorCount = 1;
        writes[1].pBufferInfo = &lightBufferInfo;

        writes[2].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[2].dstSet = descriptorSets_[index];
        writes[2].dstBinding = 2;
        writes[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        writes[2].descriptorCount = kMaxTextures;
        writes[2].pImageInfo = albedoInfos.data();

        writes[3].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[3].dstSet = descriptorSets_[index];
        writes[3].dstBinding = 3;
        writes[3].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        writes[3].descriptorCount = kMaxTextures;
        writes[3].pImageInfo = normalInfos.data();

        writes[4].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[4].dstSet = descriptorSets_[index];
        writes[4].dstBinding = 4;
        writes[4].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        writes[4].descriptorCount = kMaxTextures;
        writes[4].pImageInfo = ormInfos.data();

        writes[5].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[5].dstSet = descriptorSets_[index];
        writes[5].dstBinding = 5;
        writes[5].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        writes[5].descriptorCount = 1;
        writes[5].pImageInfo = &samplerInfo;

        vkUpdateDescriptorSets(device_, 6, writes, 0, nullptr);
    }
}

void Engine::Impl::createCommandBuffers(){
    commandBuffers_.resize(kFramesInFlight, VK_NULL_HANDLE);
    rtCommandBuffers_.resize(kFramesInFlight, VK_NULL_HANDLE);

    VkCommandBufferAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocateInfo.commandPool = commandPool_;
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandBufferCount = kFramesInFlight;

    checkVk(vkAllocateCommandBuffers(device_, &allocateInfo, commandBuffers_.data()), "vkAllocateCommandBuffers");
    checkVk(vkAllocateCommandBuffers(device_, &allocateInfo, rtCommandBuffers_.data()), "vkAllocateCommandBuffers(RT)");
}

void Engine::Impl::createSyncObjects(){
    VkSemaphoreCreateInfo semaphoreInfo{};
    semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    imageAvailableSemaphores_.resize(kFramesInFlight, VK_NULL_HANDLE);
    renderFinishedSemaphores_.resize(swapchainImages_.size(), VK_NULL_HANDLE);
    inFlightFences_.resize(kFramesInFlight, VK_NULL_HANDLE);

    for(uint32_t index = 0; index < kFramesInFlight; ++index){
        checkVk(
            vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &imageAvailableSemaphores_[index]),
            "vkCreateSemaphore"
        );
        checkVk(vkCreateFence(device_, &fenceInfo, nullptr, &inFlightFences_[index]), "vkCreateFence");
    }

    for(size_t index = 0; index < renderFinishedSemaphores_.size(); ++index){
        checkVk(
            vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &renderFinishedSemaphores_[index]),
            "vkCreateSemaphore"
        );
    }
}

void Engine::Impl::destroySyncObjects(){
    if(device_ == VK_NULL_HANDLE){
        return;
    }

    for(VkSemaphore semaphore : imageAvailableSemaphores_){
        if(semaphore != VK_NULL_HANDLE){
            vkDestroySemaphore(device_, semaphore, nullptr);
        }
    }
    imageAvailableSemaphores_.clear();

    for(VkSemaphore semaphore : renderFinishedSemaphores_){
        if(semaphore != VK_NULL_HANDLE){
            vkDestroySemaphore(device_, semaphore, nullptr);
        }
    }
    renderFinishedSemaphores_.clear();

    for(VkFence fence : inFlightFences_){
        if(fence != VK_NULL_HANDLE){
            vkDestroyFence(device_, fence, nullptr);
        }
    }
    inFlightFences_.clear();
}

void Engine::Impl::destroyFrameUniformBuffers(){
    for(size_t index = 0; index < cameraUniformBuffers_.size(); ++index){
        if(index < cameraUniformMapped_.size() && cameraUniformMapped_[index] != nullptr){
            vkUnmapMemory(device_, cameraUniformMemories_[index]);
        }

        if(cameraUniformBuffers_[index] != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, cameraUniformBuffers_[index], nullptr);
        }
    }

    for(VkDeviceMemory memory : cameraUniformMemories_){
        if(memory != VK_NULL_HANDLE){
            vkFreeMemory(device_, memory, nullptr);
        }
    }

    cameraUniformBuffers_.clear();
    cameraUniformMemories_.clear();
    cameraUniformMapped_.clear();

    for(size_t index = 0; index < lightBuffers_.size(); ++index){
        if(index < lightMapped_.size() && lightMapped_[index] != nullptr){
            vkUnmapMemory(device_, lightMemories_[index]);
        }

        if(lightBuffers_[index] != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, lightBuffers_[index], nullptr);
        }
    }

    for(VkDeviceMemory memory : lightMemories_){
        if(memory != VK_NULL_HANDLE){
            vkFreeMemory(device_, memory, nullptr);
        }
    }

    lightBuffers_.clear();
    lightMemories_.clear();
    lightMapped_.clear();
}

void Engine::Impl::ensureCameraUniformCapacity(uint32_t required){
    if(required <= cameraUniformCapacity_){
        return;
    }

    checkVk(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle");

    if(descriptorPool_ != VK_NULL_HANDLE){
        vkDestroyDescriptorPool(device_, descriptorPool_, nullptr);
        descriptorPool_ = VK_NULL_HANDLE;
    }

    destroyFrameUniformBuffers();

    uint32_t capacity = cameraUniformCapacity_ == 0 ? 8 : cameraUniformCapacity_;
    while(capacity < required){
        capacity *= 2;
    }

    cameraUniformCapacity_ = capacity;
    createFrameUniformBuffers();
    createDescriptorPool();
    createDescriptorSets();
}

void Engine::Impl::ensureSkinCapacity(VkDeviceSize requiredPaletteBytes, uint32_t requiredSets){
    const bool needPaletteCapacity = requiredPaletteBytes > skinPaletteCapacity_;
    const bool needDescriptorCapacity = requiredSets > skinDescriptorCapacity_;

    if(!needPaletteCapacity && !needDescriptorCapacity){
        return;
    }

    checkVk(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle");

    if(needPaletteCapacity){
        for(VkBuffer buffer : skinPaletteBuffers_){
            if(buffer != VK_NULL_HANDLE){
                vkDestroyBuffer(device_, buffer, nullptr);
            }
        }

        for(VkDeviceMemory memory : skinPaletteMemories_){
            if(memory != VK_NULL_HANDLE){
                vkFreeMemory(device_, memory, nullptr);
            }
        }

        skinPaletteBuffers_.assign(kFramesInFlight, VK_NULL_HANDLE);
        skinPaletteMemories_.assign(kFramesInFlight, VK_NULL_HANDLE);
        skinPaletteMapped_.assign(kFramesInFlight, nullptr);

        VkDeviceSize capacity = skinPaletteCapacity_ == 0 ? 4096 : skinPaletteCapacity_;

        while(capacity < requiredPaletteBytes){
            capacity *= 2;
        }

        capacity = alignUp(capacity, skinPaletteAlignment_);

        for(uint32_t frame = 0; frame < kFramesInFlight; ++frame){
            createBuffer(
                capacity,
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                skinPaletteBuffers_[frame],
                skinPaletteMemories_[frame]
            );
            checkVk(
                vkMapMemory(device_, skinPaletteMemories_[frame], 0, capacity, 0, &skinPaletteMapped_[frame]),
                "vkMapMemory(skin palette)"
            );
            std::memset(skinPaletteMapped_[frame], 0, static_cast<size_t>(capacity));
        }

        skinPaletteCapacity_ = capacity;
    }

    if(needDescriptorCapacity){
        for(VkDescriptorPool pool : skinDescriptorPools_){
            if(pool != VK_NULL_HANDLE){
                vkDestroyDescriptorPool(device_, pool, nullptr);
            }
        }

        skinDescriptorPools_.assign(kFramesInFlight, VK_NULL_HANDLE);
        uint32_t capacity = skinDescriptorCapacity_ == 0 ? 4 : skinDescriptorCapacity_;

        while(capacity < requiredSets){
            capacity *= 2;
        }

        for(uint32_t frame = 0; frame < kFramesInFlight; ++frame){
            VkDescriptorPoolSize poolSize{};
            poolSize.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            poolSize.descriptorCount = capacity * 2;

            VkDescriptorPoolCreateInfo createInfo{};
            createInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
            createInfo.poolSizeCount = 1;
            createInfo.pPoolSizes = &poolSize;
            createInfo.maxSets = capacity;

            checkVk(
                vkCreateDescriptorPool(device_, &createInfo, nullptr, &skinDescriptorPools_[frame]),
                "vkCreateDescriptorPool(skin)"
            );
        }

        skinDescriptorCapacity_ = capacity;
    }
}

void Engine::Impl::prepareSkinFrame(
    std::vector<RenderItem>& items,
    const std::vector<VkDeviceSize>& paletteOffsets,
    const std::vector<size_t>& skinnedItems
){
    if(skinnedItems.empty()){
        return;
    }

    VkDescriptorPool pool = skinDescriptorPools_[currentFrame_];
    checkVk(vkResetDescriptorPool(device_, pool, 0), "vkResetDescriptorPool(skin)");

    std::vector<VkDescriptorSetLayout> layouts(
        skinnedItems.size(),
        skinDescriptorSetLayout_
    );
    std::vector<VkDescriptorSet> sets(skinnedItems.size(), VK_NULL_HANDLE);

    VkDescriptorSetAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocateInfo.descriptorPool = pool;
    allocateInfo.descriptorSetCount = static_cast<uint32_t>(skinnedItems.size());
    allocateInfo.pSetLayouts = layouts.data();
    checkVk(vkAllocateDescriptorSets(device_, &allocateInfo, sets.data()), "vkAllocateDescriptorSets(skin)");

    char* paletteBase = static_cast<char*>(skinPaletteMapped_[currentFrame_]);

    for(size_t skinIndex = 0; skinIndex < skinnedItems.size(); ++skinIndex){
        RenderItem& item = items[skinnedItems[skinIndex]];
        const VkDeviceSize paletteBytes =
            static_cast<VkDeviceSize>(item.skinPalette.size()) * sizeof(glm::mat4);
        const VkDeviceSize influenceBytes =
            static_cast<VkDeviceSize>(item.gpuMesh->influenceCount) * sizeof(GpuInfluence);

        if(paletteBytes > maxStorageBufferRange_){
            throw std::runtime_error(
                "Skin palette for an object exceeds the device's maxStorageBufferRange"
            );
        }

        if(influenceBytes > maxStorageBufferRange_){
            throw std::runtime_error(
                "Vertex influence table for an object exceeds the device's maxStorageBufferRange"
            );
        }

        std::memcpy(
            paletteBase + paletteOffsets[skinnedItems[skinIndex]],
            item.skinPalette.data(),
            static_cast<size_t>(paletteBytes)
        );

        VkDescriptorBufferInfo paletteInfo{};
        paletteInfo.buffer = skinPaletteBuffers_[currentFrame_];
        paletteInfo.offset = paletteOffsets[skinnedItems[skinIndex]];
        paletteInfo.range = paletteBytes;

        VkDescriptorBufferInfo influenceInfo{};
        influenceInfo.buffer = item.gpuMesh->influenceBuffer;
        influenceInfo.offset = 0;
        influenceInfo.range = influenceBytes;

        VkWriteDescriptorSet writes[2]{};
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet = sets[skinIndex];
        writes[0].dstBinding = 0;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[0].descriptorCount = 1;
        writes[0].pBufferInfo = &paletteInfo;

        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet = sets[skinIndex];
        writes[1].dstBinding = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[1].descriptorCount = 1;
        writes[1].pBufferInfo = &influenceInfo;

        vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
        item.skinSet = sets[skinIndex];
    }
}

void Engine::Impl::destroySkinResources(){
    for(VkBuffer buffer : skinPaletteBuffers_){
        if(buffer != VK_NULL_HANDLE){
            vkDestroyBuffer(device_, buffer, nullptr);
        }
    }
    skinPaletteBuffers_.clear();

    for(VkDeviceMemory memory : skinPaletteMemories_){
        if(memory != VK_NULL_HANDLE){
            vkFreeMemory(device_, memory, nullptr);
        }
    }
    skinPaletteMemories_.clear();
    skinPaletteMapped_.clear();
    skinPaletteCapacity_ = 0;

    for(VkDescriptorPool pool : skinDescriptorPools_){
        if(pool != VK_NULL_HANDLE){
            vkDestroyDescriptorPool(device_, pool, nullptr);
        }
    }
    skinDescriptorPools_.clear();
    skinDescriptorCapacity_ = 0;
}

void Engine::Impl::recreateSwapchain(){
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window_, &width, &height);

    if(width == 0 || height == 0){
        return;
    }

    checkVk(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle");

    destroySyncObjects();
    destroyRayTracingResources();
    destroyOitResources();
    destroyImageGraphPlanResources();
    cleanupSwapchain();
    createSwapchain();
    createImageViews();
    createDepthResources();
    createFramebuffers();
    createOitResources();
    createRayTracingResources();
    createSyncObjects();
}

void Engine::Impl::cleanupSwapchain(){
    if(device_ == VK_NULL_HANDLE){
        return;
    }

    for(VkFramebuffer framebuffer : framebuffers_){
        if(framebuffer != VK_NULL_HANDLE){
            vkDestroyFramebuffer(device_, framebuffer, nullptr);
        }
    }
    framebuffers_.clear();

    if(depthImageView_ != VK_NULL_HANDLE){
        vkDestroyImageView(device_, depthImageView_, nullptr);
        depthImageView_ = VK_NULL_HANDLE;
    }

    if(depthImage_ != VK_NULL_HANDLE){
        vkDestroyImage(device_, depthImage_, nullptr);
        depthImage_ = VK_NULL_HANDLE;
    }

    if(depthImageMemory_ != VK_NULL_HANDLE){
        vkFreeMemory(device_, depthImageMemory_, nullptr);
        depthImageMemory_ = VK_NULL_HANDLE;
    }

    for(VkImageView imageView : swapchainImageViews_){
        if(imageView != VK_NULL_HANDLE){
            vkDestroyImageView(device_, imageView, nullptr);
        }
    }
    swapchainImageViews_.clear();

    if(swapchain_ != VK_NULL_HANDLE){
        vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }

    swapchainImages_.clear();
}

void Engine::Impl::createImageGraphPipelines(){
    if(imageOpPipelineLayout_ != VK_NULL_HANDLE){
        return;
    }

    VkDescriptorSetLayoutBinding bindings[2]{};
    for(uint32_t index = 0; index < 2; ++index){
        bindings[index].binding = index;
        bindings[index].descriptorType =
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[index].descriptorCount = 1;
        bindings[index].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }

    VkDescriptorSetLayoutCreateInfo setLayoutInfo{};
    setLayoutInfo.sType =
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    setLayoutInfo.bindingCount = 2;
    setLayoutInfo.pBindings = bindings;
    checkVk(
        vkCreateDescriptorSetLayout(
            device_,
            &setLayoutInfo,
            nullptr,
            &imageOpDescriptorSetLayout_
        ),
        "vkCreateDescriptorSetLayout(image op)"
    );

    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(ImageOpPushConstants);

    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &imageOpDescriptorSetLayout_;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    checkVk(
        vkCreatePipelineLayout(
            device_,
            &layoutInfo,
            nullptr,
            &imageOpPipelineLayout_
        ),
        "vkCreatePipelineLayout(image op)"
    );

    VkAttachmentDescription colorAttachment{};
    colorAttachment.format = swapchainFormat_;
    colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorReference{};
    colorReference.attachment = 0;
    colorReference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorReference;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.srcAccessMask = 0;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    renderPassInfo.attachmentCount = 1;
    renderPassInfo.pAttachments = &colorAttachment;
    renderPassInfo.subpassCount = 1;
    renderPassInfo.pSubpasses = &subpass;
    renderPassInfo.dependencyCount = 1;
    renderPassInfo.pDependencies = &dependency;
    checkVk(
        vkCreateRenderPass(
            device_,
            &renderPassInfo,
            nullptr,
            &imageToolRenderPass_
        ),
        "vkCreateRenderPass(image tool)"
    );

    const VkShaderModule vertexShader = createShaderModule(
        engine_image_shaders::kImageOpVertexSpirv,
        sizeof(engine_image_shaders::kImageOpVertexSpirv) /
            sizeof(engine_image_shaders::kImageOpVertexSpirv[0])
    );
    const VkShaderModule fragmentShader = createShaderModule(
        engine_image_shaders::kImageOpFragmentSpirv,
        sizeof(engine_image_shaders::kImageOpFragmentSpirv) /
            sizeof(engine_image_shaders::kImageOpFragmentSpirv[0])
    );

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType =
        VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexShader;
    stages[0].pName = "main";
    stages[1].sType =
        VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentShader;
    stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType =
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType =
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType =
        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType =
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType =
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType =
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_FALSE;
    depthStencil.depthWriteEnable = VK_FALSE;

    const VkDynamicState dynamicStates[] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR
    };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType =
        VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = 2;
    dynamicState.pDynamicStates = dynamicStates;

    const auto createPipeline = [&](
        VkRenderPass renderPass,
        bool blend
    ) -> VkPipeline{
        VkPipelineColorBlendAttachmentState blendAttachment{};
        blendAttachment.blendEnable = blend ? VK_TRUE : VK_FALSE;
        if(blend){
            blendAttachment.srcColorBlendFactor =
                VK_BLEND_FACTOR_SRC_ALPHA;
            blendAttachment.dstColorBlendFactor =
                VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
            blendAttachment.srcAlphaBlendFactor =
                VK_BLEND_FACTOR_ONE;
            blendAttachment.dstAlphaBlendFactor =
                VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
        }
        blendAttachment.colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
            VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo colorBlending{};
        colorBlending.sType =
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        colorBlending.attachmentCount = 1;
        colorBlending.pAttachments = &blendAttachment;

        VkGraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType =
            VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2;
        pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &vertexInput;
        pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState;
        pipelineInfo.pRasterizationState = &rasterization;
        pipelineInfo.pMultisampleState = &multisampling;
        pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &colorBlending;
        pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = imageOpPipelineLayout_;
        pipelineInfo.renderPass = renderPass;
        pipelineInfo.subpass = 0;

        VkPipeline pipeline = VK_NULL_HANDLE;
        checkVk(
            vkCreateGraphicsPipelines(
                device_,
                VK_NULL_HANDLE,
                1,
                &pipelineInfo,
                nullptr,
                &pipeline
            ),
            "vkCreateGraphicsPipelines(image op)"
        );
        return pipeline;
    };

    imageToolPipeline_ = createPipeline(imageToolRenderPass_, false);
    canvasDisplayPipeline_ = createPipeline(renderPass_, true);

    VkShaderModule compositeFragmentShader = VK_NULL_HANDLE;
    try{
        const std::filesystem::path shaderDirectory =
            findShaderDirectory();
        const std::vector<uint32_t> compositeCode = readSpirv(
            shaderDirectory / "skybox_composite.frag.spv"
        );
        compositeFragmentShader = createShaderModule(
            compositeCode.data(),
            compositeCode.size()
        );

        VkPipelineShaderStageCreateInfo compositeStages[2] = {
            stages[0],
            stages[1]
        };
        compositeStages[1].module = compositeFragmentShader;

        VkPipelineColorBlendAttachmentState compositeBlend{};
        compositeBlend.blendEnable = VK_FALSE;
        compositeBlend.colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT |
            VK_COLOR_COMPONENT_G_BIT |
            VK_COLOR_COMPONENT_B_BIT |
            VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo compositeColor{};
        compositeColor.sType =
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        compositeColor.attachmentCount = 1;
        compositeColor.pAttachments = &compositeBlend;

        VkGraphicsPipelineCreateInfo compositeInfo{};
        compositeInfo.sType =
            VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        compositeInfo.stageCount = 2;
        compositeInfo.pStages = compositeStages;
        compositeInfo.pVertexInputState = &vertexInput;
        compositeInfo.pInputAssemblyState = &inputAssembly;
        compositeInfo.pViewportState = &viewportState;
        compositeInfo.pRasterizationState = &rasterization;
        compositeInfo.pMultisampleState = &multisampling;
        compositeInfo.pDepthStencilState = &depthStencil;
        compositeInfo.pColorBlendState = &compositeColor;
        compositeInfo.pDynamicState = &dynamicState;
        compositeInfo.layout = imageOpPipelineLayout_;
        compositeInfo.renderPass = renderPass_;
        compositeInfo.subpass = 0;

        const VkResult result = vkCreateGraphicsPipelines(
            device_,
            VK_NULL_HANDLE,
            1,
            &compositeInfo,
            nullptr,
            &imageGraphCompositePipeline_
        );
        vkDestroyShaderModule(
            device_,
            compositeFragmentShader,
            nullptr
        );
        compositeFragmentShader = VK_NULL_HANDLE;
        checkVk(
            result,
            "vkCreateGraphicsPipelines(image graph composite)"
        );
    }catch(const std::exception& error){
        if(compositeFragmentShader != VK_NULL_HANDLE){
            vkDestroyShaderModule(
                device_,
                compositeFragmentShader,
                nullptr
            );
        }
        std::fprintf(
            stderr,
            "[engine] image graph skybox composite unavailable: %s\n",
            error.what()
        );
    }

    vkDestroyShaderModule(device_, vertexShader, nullptr);
    vkDestroyShaderModule(device_, fragmentShader, nullptr);
}

void Engine::Impl::destroyImageGraphPipelines(){
    if(device_ == VK_NULL_HANDLE){
        return;
    }
    if(imageToolPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, imageToolPipeline_, nullptr);
        imageToolPipeline_ = VK_NULL_HANDLE;
    }
    if(canvasDisplayPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, canvasDisplayPipeline_, nullptr);
        canvasDisplayPipeline_ = VK_NULL_HANDLE;
    }
    if(imageGraphCompositePipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(
            device_,
            imageGraphCompositePipeline_,
            nullptr
        );
        imageGraphCompositePipeline_ = VK_NULL_HANDLE;
    }
    if(imageOpPipelineLayout_ != VK_NULL_HANDLE){
        vkDestroyPipelineLayout(device_, imageOpPipelineLayout_, nullptr);
        imageOpPipelineLayout_ = VK_NULL_HANDLE;
    }
    if(imageOpDescriptorSetLayout_ != VK_NULL_HANDLE){
        vkDestroyDescriptorSetLayout(
            device_,
            imageOpDescriptorSetLayout_,
            nullptr
        );
        imageOpDescriptorSetLayout_ = VK_NULL_HANDLE;
    }
    if(imageToolRenderPass_ != VK_NULL_HANDLE){
        vkDestroyRenderPass(device_, imageToolRenderPass_, nullptr);
        imageToolRenderPass_ = VK_NULL_HANDLE;
    }
}

bool Engine::Impl::mappingGraphUsesImageTools() const{
    return ::mappingGraphUsesImageTools(pipelineMappingGraph_);
}

void Engine::Impl::destroyImageGraphPlanResources(){
    if(device_ == VK_NULL_HANDLE){
        imageGraphCameraTargets_.clear();
        imageGraphOutputs_.clear();
        imageGraphOperations_.clear();
        imageGraphCanvasDraws_.clear();
        imageGraphDescriptorPool_ = VK_NULL_HANDLE;
        imageGraphSignature_.clear();
        imageGraphPlanReady_ = false;
        return;
    }

    if(imageGraphDescriptorPool_ != VK_NULL_HANDLE){
        vkDestroyDescriptorPool(
            device_,
            imageGraphDescriptorPool_,
            nullptr
        );
        imageGraphDescriptorPool_ = VK_NULL_HANDLE;
    }

    for(ImageGraphOutput& output : imageGraphOutputs_){
        if(output.cameraIndex >= 0){
            continue;
        }
        if(output.framebuffer != VK_NULL_HANDLE){
            vkDestroyFramebuffer(device_, output.framebuffer, nullptr);
        }
        if(output.imageView != VK_NULL_HANDLE){
            vkDestroyImageView(device_, output.imageView, nullptr);
        }
        if(output.image != VK_NULL_HANDLE){
            vkDestroyImage(device_, output.image, nullptr);
        }
        if(output.imageMemory != VK_NULL_HANDLE){
            vkFreeMemory(device_, output.imageMemory, nullptr);
        }
    }
    imageGraphOutputs_.clear();

    for(ImageGraphCameraTarget& target : imageGraphCameraTargets_){
        if(target.framebuffer != VK_NULL_HANDLE){
            vkDestroyFramebuffer(device_, target.framebuffer, nullptr);
        }
        if(target.skyboxFramebuffer != VK_NULL_HANDLE){
            vkDestroyFramebuffer(
                device_,
                target.skyboxFramebuffer,
                nullptr
            );
        }
        if(target.depthView != VK_NULL_HANDLE){
            vkDestroyImageView(device_, target.depthView, nullptr);
        }
        if(target.depthImage != VK_NULL_HANDLE){
            vkDestroyImage(device_, target.depthImage, nullptr);
        }
        if(target.depthMemory != VK_NULL_HANDLE){
            vkFreeMemory(device_, target.depthMemory, nullptr);
        }
        if(target.imageView != VK_NULL_HANDLE){
            vkDestroyImageView(device_, target.imageView, nullptr);
        }
        if(target.image != VK_NULL_HANDLE){
            vkDestroyImage(device_, target.image, nullptr);
        }
        if(target.imageMemory != VK_NULL_HANDLE){
            vkFreeMemory(device_, target.imageMemory, nullptr);
        }
        if(target.skyboxImageView != VK_NULL_HANDLE){
            vkDestroyImageView(
                device_,
                target.skyboxImageView,
                nullptr
            );
        }
        if(target.skyboxImage != VK_NULL_HANDLE){
            vkDestroyImage(
                device_,
                target.skyboxImage,
                nullptr
            );
        }
        if(target.skyboxImageMemory != VK_NULL_HANDLE){
            vkFreeMemory(
                device_,
                target.skyboxImageMemory,
                nullptr
            );
        }
    }
    imageGraphCameraTargets_.clear();
    imageGraphOperations_.clear();
    imageGraphCanvasDraws_.clear();
    imageGraphSignature_.clear();
    imageGraphPlanReady_ = false;
}

bool Engine::Impl::ensureImageGraphResources(
    const std::vector<CameraView>& cameras,
    const std::vector<CanvasView>& canvases
){
    const PipelineMappingGraph& graph = pipelineMappingGraph_;
    const std::size_t nodeCount = graph.nodes.size();
    const auto cameraPixelSize = [&](const CameraView& camera){
        int width = camera.targetWidth;
        int height = camera.targetHeight;
        if(width <= 0 || height <= 0){
            width = static_cast<int>(std::lround(
                camera.viewport.z *
                static_cast<float>(swapchainExtent_.width)
            ));
            height = static_cast<int>(std::lround(
                camera.viewport.w *
                static_cast<float>(swapchainExtent_.height)
            ));
        }
        if(width <= 0){
            width = static_cast<int>(swapchainExtent_.width);
        }
        if(height <= 0){
            height = static_cast<int>(swapchainExtent_.height);
        }
        const int limit = std::max(1, static_cast<int>(maxImageDimension2D_));
        return std::pair<uint32_t, uint32_t>{
            static_cast<uint32_t>(std::clamp(width, 1, limit)),
            static_cast<uint32_t>(std::clamp(height, 1, limit))
        };
    };
    const auto canvasPixelSize = [&](const CanvasView& canvas){
        const int limit = std::max(1, static_cast<int>(maxImageDimension2D_));
        const int width = static_cast<int>(std::lround(
            canvas.rect.z * static_cast<float>(swapchainExtent_.width)
        ));
        const int height = static_cast<int>(std::lround(
            canvas.rect.w * static_cast<float>(swapchainExtent_.height)
        ));
        return std::pair<uint32_t, uint32_t>{
            static_cast<uint32_t>(std::clamp(width, 1, limit)),
            static_cast<uint32_t>(std::clamp(height, 1, limit))
        };
    };

    std::ostringstream signature;
    signature << swapchainExtent_.width << 'x' << swapchainExtent_.height
              << '|' << nodeCount << '|';
    for(std::size_t index = 0; index < nodeCount; ++index){
        const PipelineMappingNode& node = graph.nodes[index];
        signature << static_cast<int>(effectiveMappingNodeKind(node)) << ':'
                  << reinterpret_cast<std::uintptr_t>(node.object3D) << ':'
                  << reinterpret_cast<std::uintptr_t>(node.object2D) << ':'
                  << node.value << ':' << node.image.size() << ':' << node.image
                  << ';';
    }
    for(const PipelineMappingLink& link : graph.links){
        signature << link.from << '>' << link.to << ':'
                  << (link.kind == PipelineMappingPortKind::Image ? 'i' : 'n')
                  << (link.dynamic ? 'd' : 's')
                  << link.fromPort << ':' << link.toPort << ';';
    }
    signature << "|order:";
    for(const int nodeIndex : graph.order){
        signature << nodeIndex << ',';
    }
    signature << "|cameras:";
    for(const CameraView& camera : cameras){
        const auto size = cameraPixelSize(camera);
        signature << reinterpret_cast<std::uintptr_t>(camera.object) << '='
                  << camera.targetWidth << 'x' << camera.targetHeight << '@'
                  << size.first << 'x' << size.second
                  << ';';
    }
    signature << "|canvases:";
    for(const CanvasView& canvas : canvases){
        const auto size = canvasPixelSize(canvas);
        signature << reinterpret_cast<std::uintptr_t>(canvas.canvasObject) << ':'
                  << reinterpret_cast<std::uintptr_t>(canvas.camera) << '@'
                  << size.first << 'x' << size.second << ';';
    }
    if(imageGraphPlanReady_ &&
       imageGraphSignature_ == signature.str()){
        return true;
    }

    vkDeviceWaitIdle(device_);
    destroyImageGraphPlanResources();

    std::unordered_map<BasicObject2D*, int> canvasViewByObject;
    std::unordered_map<BasicObject*, int> cameraViewByObject;
    for(std::size_t index = 0; index < canvases.size(); ++index){
        if(canvases[index].canvasObject != nullptr){
            canvasViewByObject[canvases[index].canvasObject] =
                static_cast<int>(index);
        }
    }
    for(std::size_t index = 0; index < cameras.size(); ++index){
        if(cameras[index].object != nullptr){
            cameraViewByObject[cameras[index].object] =
                static_cast<int>(index);
        }
    }

    std::vector<int> cameraNodeIndexByView(cameras.size(), -1);
    std::unordered_map<BasicObject2D*, int> canvasNodeByObject;
    std::vector<std::pair<uint32_t, uint32_t>> canvasNodeSizes(
        nodeCount,
        {0, 0}
    );
    for(std::size_t index = 0; index < nodeCount; ++index){
        const PipelineMappingNode& node = graph.nodes[index];
        const PipelineMappingNodeKind kind = effectiveMappingNodeKind(node);
        if(kind == PipelineMappingNodeKind::Camera &&
           node.object3D != nullptr){
            const auto cameraIt = cameraViewByObject.find(node.object3D);
            if(cameraIt != cameraViewByObject.end() &&
               cameraNodeIndexByView[static_cast<std::size_t>(cameraIt->second)] < 0){
                cameraNodeIndexByView[
                    static_cast<std::size_t>(cameraIt->second)
                ] = static_cast<int>(index);
            }
        }else if(kind == PipelineMappingNodeKind::Canvas &&
                 node.object2D != nullptr){
            canvasNodeByObject[node.object2D] = static_cast<int>(index);
            const auto viewIt = canvasViewByObject.find(node.object2D);
            if(viewIt != canvasViewByObject.end()){
                canvasNodeSizes[index] = canvasPixelSize(
                    canvases[static_cast<std::size_t>(viewIt->second)]
                );
            }
        }
    }

    std::vector<std::vector<int>> outgoing(nodeCount);
    for(std::size_t linkIndex = 0; linkIndex < graph.links.size(); ++linkIndex){
        const PipelineMappingLink& link = graph.links[linkIndex];
        if(link.kind != PipelineMappingPortKind::Image ||
           link.from < 0 || link.to < 0 ||
           static_cast<std::size_t>(link.from) >= nodeCount ||
           static_cast<std::size_t>(link.to) >= nodeCount){
            continue;
        }
        if(link.dynamic){
            outgoing[static_cast<std::size_t>(link.from)].push_back(
                static_cast<int>(linkIndex)
            );
        }
    }

    std::function<bool(int, const std::string&, std::unordered_set<int>&,
                       uint32_t&, uint32_t&)> findSink;
    findSink = [&](int nodeIndex, const std::string& port,
                   std::unordered_set<int>& visited,
                   uint32_t& width, uint32_t& height) -> bool{
        if(nodeIndex < 0 || static_cast<std::size_t>(nodeIndex) >= nodeCount){
            return false;
        }
        for(const int linkIndex : outgoing[static_cast<std::size_t>(nodeIndex)]){
            const PipelineMappingLink& link = graph.links[
                static_cast<std::size_t>(linkIndex)
            ];
            if(link.fromPort != port){
                continue;
            }
            const int targetIndex = link.to;
            if(targetIndex < 0 ||
               static_cast<std::size_t>(targetIndex) >= nodeCount){
                continue;
            }
            const PipelineMappingNodeKind targetKind =
                effectiveMappingNodeKind(
                    graph.nodes[static_cast<std::size_t>(targetIndex)]
                );
            if(targetKind == PipelineMappingNodeKind::Canvas){
                const auto& size =
                    canvasNodeSizes[static_cast<std::size_t>(targetIndex)];
                if(size.first > 0 && size.second > 0){
                    width = size.first;
                    height = size.second;
                    return true;
                }
                continue;
            }
            if(!visited.insert(targetIndex).second){
                continue;
            }
            std::vector<std::string> outputPorts;
            appendImageOutputPorts(targetKind, outputPorts);
            for(const std::string& outputPort : outputPorts){
                if(findSink(
                       targetIndex,
                       outputPort,
                       visited,
                       width,
                       height
                   )){
                    return true;
                }
            }
        }
        return false;
    };

    const VkImageView whiteView = albedoTextures_.empty()
        ? VK_NULL_HANDLE
        : albedoTextures_[0].view;

    const auto createColorTarget = [&](
        uint32_t width,
        uint32_t height,
        VkImage& image,
        VkDeviceMemory& memory,
        VkImageView& view
    ){
        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = swapchainFormat_;
        imageInfo.extent = {width, height, 1};
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage =
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        checkVk(
            vkCreateImage(device_, &imageInfo, nullptr, &image),
            "vkCreateImage(image graph)"
        );
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device_, image, &requirements);
        VkMemoryAllocateInfo allocateInfo{};
        allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocateInfo.allocationSize = requirements.size;
        allocateInfo.memoryTypeIndex = findMemoryType(
            requirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
        );
        checkVk(
            vkAllocateMemory(device_, &allocateInfo, nullptr, &memory),
            "vkAllocateMemory(image graph)"
        );
        checkVk(
            vkBindImageMemory(device_, image, memory, 0),
            "vkBindImageMemory(image graph)"
        );
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = swapchainFormat_;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.layerCount = 1;
        checkVk(
            vkCreateImageView(device_, &viewInfo, nullptr, &view),
            "vkCreateImageView(image graph)"
        );
    };

    const auto createDepthTarget = [&](
        ImageGraphCameraTarget& target
    ){
        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = depthFormat_;
        imageInfo.extent = {target.width, target.height, 1};
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        checkVk(
            vkCreateImage(device_, &imageInfo, nullptr, &target.depthImage),
            "vkCreateImage(image graph depth)"
        );
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device_, target.depthImage, &requirements);
        VkMemoryAllocateInfo allocateInfo{};
        allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocateInfo.allocationSize = requirements.size;
        allocateInfo.memoryTypeIndex = findMemoryType(
            requirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
        );
        checkVk(
            vkAllocateMemory(device_, &allocateInfo, nullptr, &target.depthMemory),
            "vkAllocateMemory(image graph depth)"
        );
        checkVk(
            vkBindImageMemory(
                device_,
                target.depthImage,
                target.depthMemory,
                0
            ),
            "vkBindImageMemory(image graph depth)"
        );
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = target.depthImage;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = depthFormat_;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        if(hasStencilComponent(depthFormat_)){
            viewInfo.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
        }
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.layerCount = 1;
        checkVk(
            vkCreateImageView(device_, &viewInfo, nullptr, &target.depthView),
            "vkCreateImageView(image graph depth)"
        );
    };

    const auto createFramebuffer = [&](
        VkRenderPass renderPass,
        VkImageView colorView,
        VkImageView depthView,
        uint32_t width,
        uint32_t height,
        VkFramebuffer& framebuffer
    ){
        VkImageView attachments[2] = {colorView, depthView};
        VkFramebufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        info.renderPass = renderPass;
        info.attachmentCount = depthView != VK_NULL_HANDLE ? 2 : 1;
        info.pAttachments = attachments;
        info.width = width;
        info.height = height;
        info.layers = 1;
        checkVk(
            vkCreateFramebuffer(device_, &info, nullptr, &framebuffer),
            "vkCreateFramebuffer(image graph)"
        );
    };

    imageGraphCameraTargets_.reserve(cameras.size());
    for(const CameraView& camera : cameras){
        const auto size = cameraPixelSize(camera);
        ImageGraphCameraTarget target;
        target.width = size.first;
        target.height = size.second;
        createColorTarget(
            target.width,
            target.height,
            target.image,
            target.imageMemory,
            target.imageView
        );
        createDepthTarget(target);
        createFramebuffer(
            renderPass_,
            target.imageView,
            target.depthView,
            target.width,
            target.height,
            target.framebuffer
        );
        createColorTarget(
            target.width,
            target.height,
            target.skyboxImage,
            target.skyboxImageMemory,
            target.skyboxImageView
        );
        createFramebuffer(
            imageToolRenderPass_,
            target.skyboxImageView,
            VK_NULL_HANDLE,
            target.width,
            target.height,
            target.skyboxFramebuffer
        );
        imageGraphCameraTargets_.push_back(std::move(target));
    }

    for(std::size_t cameraIndex = 0; cameraIndex < cameras.size(); ++cameraIndex){
        const ImageGraphCameraTarget& target =
            imageGraphCameraTargets_[cameraIndex];
        ImageGraphOutput output;
        output.nodeIndex = cameraNodeIndexByView[cameraIndex];
        output.cameraIndex = static_cast<int>(cameraIndex);
        output.port = "image";
        output.width = target.width;
        output.height = target.height;
        output.imageView = target.imageView;
        imageGraphOutputs_.push_back(std::move(output));
    }

    for(std::size_t nodeIndex = 0; nodeIndex < nodeCount; ++nodeIndex){
        const PipelineMappingNode& node = graph.nodes[nodeIndex];
        const PipelineMappingNodeKind kind = effectiveMappingNodeKind(node);
        if(kind == PipelineMappingNodeKind::Camera ||
           kind == PipelineMappingNodeKind::Canvas ||
           kind == PipelineMappingNodeKind::ValueSource){
            continue;
        }
        std::vector<std::string> outputPorts;
        appendImageOutputPorts(kind, outputPorts);
        for(const std::string& port : outputPorts){
            uint32_t width = 0;
            uint32_t height = 0;
            std::unordered_set<int> visited;
            if(!findSink(
                   static_cast<int>(nodeIndex),
                   port,
                   visited,
                   width,
                   height
               )){
                continue;
            }
            ImageGraphOutput output;
            output.nodeIndex = static_cast<int>(nodeIndex);
            output.port = port;
            output.width = width;
            output.height = height;
            createColorTarget(
                width,
                height,
                output.image,
                output.imageMemory,
                output.imageView
            );
            createFramebuffer(
                imageToolRenderPass_,
                output.imageView,
                VK_NULL_HANDLE,
                width,
                height,
                output.framebuffer
            );
            imageGraphOutputs_.push_back(std::move(output));
        }
    }

    const auto findOutputByNodePort = [&](
        int nodeIndex,
        const std::string& port
    ) -> int{
        for(std::size_t index = 0; index < imageGraphOutputs_.size(); ++index){
            if(imageGraphOutputs_[index].nodeIndex == nodeIndex &&
               imageGraphOutputs_[index].port == port){
                return static_cast<int>(index);
            }
        }
        return -1;
    };
    const auto findCameraOutput = [&](int cameraIndex) -> int{
        for(std::size_t index = 0; index < imageGraphOutputs_.size(); ++index){
            if(imageGraphOutputs_[index].cameraIndex == cameraIndex &&
               imageGraphOutputs_[index].port == "image"){
                return static_cast<int>(index);
            }
        }
        return -1;
    };

    struct PendingCanvas {
        int canvasIndex = -1;
        int outputIndex = -1;
    };
    std::vector<PendingCanvas> pendingCanvases;
    for(std::size_t canvasIndex = 0; canvasIndex < canvases.size(); ++canvasIndex){
        const CanvasView& canvas = canvases[canvasIndex];
        int outputIndex = -1;
        const auto canvasNodeIt =
            canvas.canvasObject != nullptr
                ? canvasNodeByObject.find(canvas.canvasObject)
                : canvasNodeByObject.end();
        if(canvasNodeIt != canvasNodeByObject.end()){
            const int canvasNodeIndex = canvasNodeIt->second;
            for(const PipelineMappingLink& link : graph.links){
                if(!link.dynamic ||
                   link.kind != PipelineMappingPortKind::Image ||
                   link.to != canvasNodeIndex ||
                   link.toPort != "image"){
                    continue;
                }
                outputIndex = findOutputByNodePort(
                    link.from,
                    link.fromPort
                );
                if(outputIndex >= 0){
                    break;
                }
            }
        }else if(canvas.camera != nullptr){
            const auto cameraIt = cameraViewByObject.find(canvas.camera);
            if(cameraIt != cameraViewByObject.end()){
                outputIndex = findCameraOutput(cameraIt->second);
            }
        }
        if(outputIndex >= 0){
            pendingCanvases.push_back({
                static_cast<int>(canvasIndex),
                outputIndex
            });
        }
    }

    std::vector<int> operationNodeIndices;
    for(std::size_t nodeIndex = 0; nodeIndex < nodeCount; ++nodeIndex){
        const PipelineMappingNode& node = graph.nodes[nodeIndex];
        const PipelineMappingNodeKind kind = effectiveMappingNodeKind(node);
        if(!isImageToolNodeKind(kind)){
            continue;
        }
        bool hasOutput = false;
        for(const ImageGraphOutput& output : imageGraphOutputs_){
            if(output.nodeIndex == static_cast<int>(nodeIndex)){
                hasOutput = true;
                break;
            }
        }
        if(hasOutput){
            operationNodeIndices.push_back(static_cast<int>(nodeIndex));
        }
    }

    std::unordered_map<int, VkImageView> imageSourceViews;
    for(const int nodeIndex : operationNodeIndices){
        const PipelineMappingNode& node =
            graph.nodes[static_cast<std::size_t>(nodeIndex)];
        if(effectiveMappingNodeKind(node) !=
           PipelineMappingNodeKind::ImageSource){
            continue;
        }
        if(node.image.empty() || !albedoTextures_.size()){
            imageSourceViews[nodeIndex] = whiteView;
            continue;
        }
        std::filesystem::path file = std::filesystem::u8path(node.image);
        bool found = false;
        if(file.is_absolute()){
            std::error_code error;
            found = std::filesystem::is_regular_file(file, error);
        }
        if(!found && !imageAssetRoot_.empty() && !file.is_absolute()){
            std::error_code error;
            const std::filesystem::path root =
                std::filesystem::u8path(imageAssetRoot_);
            const std::filesystem::path candidates[] = {
                root / "Assets" / "Images" / file,
                root / "assets" / "images" / file
            };
            for(const std::filesystem::path& candidate : candidates){
                if(std::filesystem::is_regular_file(candidate, error)){
                    file = candidate;
                    found = true;
                    break;
                }
            }
        }
        if(!found && !file.is_absolute()){
            std::error_code error;
            std::filesystem::path directory =
                std::filesystem::current_path(error);
            for(int depth = 0; depth < 6 && !error; ++depth){
                const std::filesystem::path candidates[] = {
                    directory / file,
                    directory / "Assets" / "Images" / file,
                    directory / "assets" / "images" / file
                };
                for(const std::filesystem::path& candidate : candidates){
                    if(std::filesystem::is_regular_file(candidate, error)){
                        file = candidate;
                        found = true;
                        break;
                    }
                }
                if(found || !directory.has_parent_path()){
                    break;
                }
                directory = directory.parent_path();
            }
        }
        if(!found){
            std::fprintf(
                stderr,
                "[engine] pipeline image not found: %s\n",
                node.image.c_str()
            );
            imageSourceViews[nodeIndex] = whiteView;
            continue;
        }
        std::ifstream input(file, std::ios::binary);
        if(!input){
            imageSourceViews[nodeIndex] = whiteView;
            continue;
        }
        const std::vector<char> bytes{
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        };
        const uint32_t textureIndex = loadTextureData(
            reinterpret_cast<const uint8_t*>(bytes.data()),
            bytes.size(),
            "pipeline-image:" + file.u8string(),
            TextureRole::Albedo
        );
        imageSourceViews[nodeIndex] =
            textureIndex < albedoTextures_.size()
                ? albedoTextures_[textureIndex].view
                : whiteView;
    }

    const auto findInputView = [&](
        int nodeIndex,
        const std::string& port
    ) -> VkImageView{
        for(const PipelineMappingLink& link : graph.links){
            if(!link.dynamic ||
               link.kind != PipelineMappingPortKind::Image ||
               link.to != nodeIndex ||
               link.toPort != port){
                continue;
            }
            const int outputIndex = findOutputByNodePort(
                link.from,
                link.fromPort
            );
            if(outputIndex >= 0){
                return imageGraphOutputs_[
                    static_cast<std::size_t>(outputIndex)
                ].imageView;
            }
        }
        return whiteView;
    };

    const uint32_t maxSets = static_cast<uint32_t>(
        operationNodeIndices.size() +
        pendingCanvases.size() +
        imageGraphCameraTargets_.size()
    );
    if(maxSets > 0){
        VkDescriptorPoolSize poolSize{};
        poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        poolSize.descriptorCount = maxSets * 2;
        VkDescriptorPoolCreateInfo poolInfo{};
        poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        poolInfo.poolSizeCount = 1;
        poolInfo.pPoolSizes = &poolSize;
        poolInfo.maxSets = maxSets;
        checkVk(
            vkCreateDescriptorPool(
                device_,
                &poolInfo,
                nullptr,
                &imageGraphDescriptorPool_
            ),
            "vkCreateDescriptorPool(image graph)"
        );

        const auto allocateSet = [&]() -> VkDescriptorSet{
            VkDescriptorSetAllocateInfo allocateInfo{};
            allocateInfo.sType =
                VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            allocateInfo.descriptorPool = imageGraphDescriptorPool_;
            allocateInfo.descriptorSetCount = 1;
            allocateInfo.pSetLayouts = &imageOpDescriptorSetLayout_;
            VkDescriptorSet set = VK_NULL_HANDLE;
            checkVk(
                vkAllocateDescriptorSets(device_, &allocateInfo, &set),
                "vkAllocateDescriptorSets(image graph)"
            );
            return set;
        };
        const auto writeSet = [&](
            VkDescriptorSet set,
            VkImageView firstView,
            VkImageView secondView
        ){
            VkDescriptorImageInfo imageInfos[2]{};
            imageInfos[0].imageLayout =
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            imageInfos[0].imageView = firstView != VK_NULL_HANDLE
                ? firstView
                : whiteView;
            imageInfos[0].sampler = textureSampler_;
            imageInfos[1].imageLayout =
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            imageInfos[1].imageView = secondView != VK_NULL_HANDLE
                ? secondView
                : whiteView;
            imageInfos[1].sampler = textureSampler_;

            VkWriteDescriptorSet writes[2]{};
            for(uint32_t index = 0; index < 2; ++index){
                writes[index].sType =
                    VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                writes[index].dstSet = set;
                writes[index].dstBinding = index;
                writes[index].descriptorType =
                    VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                writes[index].descriptorCount = 1;
                writes[index].pImageInfo = &imageInfos[index];
            }
            vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
        };

        for(ImageGraphCameraTarget& target : imageGraphCameraTargets_){
            target.compositeSet = allocateSet();
            writeSet(
                target.compositeSet,
                target.skyboxImageView,
                target.skyboxImageView
            );
        }

        imageGraphOperations_.reserve(operationNodeIndices.size());
        for(const int nodeIndex : operationNodeIndices){
            const PipelineMappingNode& node =
                graph.nodes[static_cast<std::size_t>(nodeIndex)];
            const PipelineMappingNodeKind kind = effectiveMappingNodeKind(node);
            VkImageView firstView = whiteView;
            VkImageView secondView = whiteView;
            if(kind == PipelineMappingNodeKind::Invert ||
               kind == PipelineMappingNodeKind::Split ||
               kind == PipelineMappingNodeKind::Copy){
                firstView = findInputView(nodeIndex, "image");
            }else if(kind == PipelineMappingNodeKind::Blend){
                firstView = findInputView(nodeIndex, "imageA");
                secondView = findInputView(nodeIndex, "imageB");
            }else if(kind == PipelineMappingNodeKind::ImageSource){
                const auto viewIt = imageSourceViews.find(nodeIndex);
                if(viewIt != imageSourceViews.end()){
                    firstView = viewIt->second;
                }
            }
            ImageGraphOperation operation;
            operation.nodeIndex = nodeIndex;
            operation.descriptorSet = allocateSet();
            writeSet(operation.descriptorSet, firstView, secondView);
            imageGraphOperations_.push_back(operation);
        }
        imageGraphCanvasDraws_.reserve(pendingCanvases.size());
        for(const PendingCanvas& pending : pendingCanvases){
            const ImageGraphOutput& output =
                imageGraphOutputs_[static_cast<std::size_t>(pending.outputIndex)];
            ImageGraphCanvasDraw draw;
            draw.canvasIndex = pending.canvasIndex;
            draw.outputIndex = pending.outputIndex;
            draw.descriptorSet = allocateSet();
            writeSet(draw.descriptorSet, output.imageView, whiteView);
            imageGraphCanvasDraws_.push_back(draw);
        }
    }

    imageGraphSignature_ = signature.str();
    imageGraphPlanReady_ = true;
    return true;
}

void Engine::Impl::recordImageGraphCommandBuffer(
    VkCommandBuffer commandBuffer,
    uint32_t imageIndex,
    const std::vector<RenderItem>& items,
    const std::vector<CameraView>& cameras,
    const std::vector<CanvasView>& canvases,
    const std::vector<UiRect>& uiRects
){
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    checkVk(
        vkBeginCommandBuffer(commandBuffer, &beginInfo),
        "vkBeginCommandBuffer"
    );

    const auto transitionColorToShaderRead = [&](VkImage image){
        if(image == VK_NULL_HANDLE){
            return;
        }
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        barrier.subresourceRange.baseMipLevel = 0;
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.baseArrayLayer = 0;
        barrier.subresourceRange.layerCount = 1;
        barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(
            commandBuffer,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            0,
            0,
            nullptr,
            0,
            nullptr,
            1,
            &barrier
        );
    };

    VkClearValue clearValues[2]{};
    clearValues[0].color.float32[0] = 0.0f;
    clearValues[0].color.float32[1] = 0.0f;
    clearValues[0].color.float32[2] = 0.0f;
    clearValues[0].color.float32[3] = 1.0f;
    clearValues[1].depthStencil.depth = 1.0f;
    clearValues[1].depthStencil.stencil = 0;

    // Render every camera image into its own offscreen texture. This path is
    // used when the pipeline graph contains image tools.
    for(std::size_t cameraIndex = 0;
        cameraIndex < cameras.size() &&
        cameraIndex < imageGraphCameraTargets_.size();
        ++cameraIndex){
        const ImageGraphCameraTarget& target =
            imageGraphCameraTargets_[cameraIndex];
        if(target.framebuffer == VK_NULL_HANDLE){
            continue;
        }

        const CameraView& cameraView = cameras[cameraIndex];
        if(cameraView.hidden){
            // Keep the camera target alive and send a fully transparent image
            // into the image graph. Do not render skybox, background, or scene
            // contents for a hidden camera.
            VkClearValue hiddenClearValues[2]{};
            hiddenClearValues[0].color.float32[0] = 0.0f;
            hiddenClearValues[0].color.float32[1] = 0.0f;
            hiddenClearValues[0].color.float32[2] = 0.0f;
            hiddenClearValues[0].color.float32[3] = 0.0f;
            hiddenClearValues[1] = clearValues[1];

            VkRenderPassBeginInfo hiddenPassInfo{};
            hiddenPassInfo.sType =
                VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
            hiddenPassInfo.renderPass = renderPass_;
            hiddenPassInfo.framebuffer = target.framebuffer;
            hiddenPassInfo.renderArea.offset = {0, 0};
            hiddenPassInfo.renderArea.extent = {
                target.width,
                target.height
            };
            hiddenPassInfo.clearValueCount = 2;
            hiddenPassInfo.pClearValues = hiddenClearValues;
            vkCmdBeginRenderPass(
                commandBuffer,
                &hiddenPassInfo,
                VK_SUBPASS_CONTENTS_INLINE
            );
            vkCmdEndRenderPass(commandBuffer);
            transitionColorToShaderRead(target.image);
            continue;
        }
        const GpuSkyboxResource* skyboxResource = findSkyboxResource(
            cameraView.camera.skyboxMode,
            cameraView.camera.skybox
        );
        VkPipeline skyboxLayerPipeline = VK_NULL_HANDLE;
        VkPipelineLayout skyboxLayerPipelineLayout = VK_NULL_HANDLE;
        if(cameraView.camera.skyboxMode == SkyboxMode::Cubemap){
            skyboxLayerPipeline = skyboxCubemapLayerPipeline_;
            skyboxLayerPipelineLayout = skyboxCubemapLayout_;
        }else if(cameraView.camera.skyboxMode == SkyboxMode::Shader &&
                 skyboxResource != nullptr){
            skyboxLayerPipeline = skyboxResource->shaderLayerPipeline;
            skyboxLayerPipelineLayout = skyboxNoImageLayout_;
        }
        const bool useSkyboxLayer =
            skyboxResource != nullptr &&
            skyboxResource->valid &&
            skyboxLayerPipeline != VK_NULL_HANDLE &&
            skyboxLayerPipelineLayout != VK_NULL_HANDLE &&
            imageGraphCompositePipeline_ != VK_NULL_HANDLE &&
            target.skyboxFramebuffer != VK_NULL_HANDLE &&
            target.skyboxImage != VK_NULL_HANDLE &&
            target.skyboxImageView != VK_NULL_HANDLE &&
            target.compositeSet != VK_NULL_HANDLE;

        if(useSkyboxLayer){
            SkyboxPushConstants skyboxConstants{};
            skyboxConstants.inverseViewProjection =
                glm::inverse(cameraView.viewProjection);
            skyboxConstants.cameraPosition = glm::vec4(
                cameraView.worldMatrix[3].x,
                cameraView.worldMatrix[3].y,
                cameraView.worldMatrix[3].z,
                1.0f
            );
            skyboxConstants.timeVariant = glm::ivec4(
                cameraView.camera.skyboxTime,
                cameraView.camera.skyboxVariant,
                0,
                0
            );
            skyboxConstants.clearColor = glm::vec4(
                static_cast<float>(cameraView.camera.clearColor.x),
                static_cast<float>(cameraView.camera.clearColor.y),
                static_cast<float>(cameraView.camera.clearColor.z),
                static_cast<float>(cameraView.camera.clearColor.w)
            );

            VkRenderPassBeginInfo layerInfo{};
            layerInfo.sType =
                VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
            layerInfo.renderPass = imageToolRenderPass_;
            layerInfo.framebuffer = target.skyboxFramebuffer;
            layerInfo.renderArea.offset = {0, 0};
            layerInfo.renderArea.extent = {
                target.width,
                target.height
            };
            vkCmdBeginRenderPass(
                commandBuffer,
                &layerInfo,
                VK_SUBPASS_CONTENTS_INLINE
            );

            VkClearAttachment layerClear{};
            layerClear.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            layerClear.clearValue.color.float32[0] = 0.0f;
            layerClear.clearValue.color.float32[1] = 0.0f;
            layerClear.clearValue.color.float32[2] = 0.0f;
            layerClear.clearValue.color.float32[3] = 0.0f;
            VkClearRect layerClearRect{};
            layerClearRect.rect.offset = {0, 0};
            layerClearRect.rect.extent = {
                target.width,
                target.height
            };
            layerClearRect.baseArrayLayer = 0;
            layerClearRect.layerCount = 1;
            vkCmdClearAttachments(
                commandBuffer,
                1,
                &layerClear,
                1,
                &layerClearRect
            );

            VkViewport layerViewport{};
            layerViewport.width = static_cast<float>(target.width);
            layerViewport.height = static_cast<float>(target.height);
            layerViewport.maxDepth = 1.0f;
            vkCmdSetViewport(commandBuffer, 0, 1, &layerViewport);
            VkRect2D layerScissor{};
            layerScissor.extent = {target.width, target.height};
            vkCmdSetScissor(commandBuffer, 0, 1, &layerScissor);

            vkCmdBindPipeline(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                skyboxLayerPipeline
            );
            if(cameraView.camera.skyboxMode == SkyboxMode::Cubemap){
                vkCmdBindDescriptorSets(
                    commandBuffer,
                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                    skyboxLayerPipelineLayout,
                    0,
                    1,
                    &skyboxResource->descriptorSet,
                    0,
                    nullptr
                );
            }
            vkCmdPushConstants(
                commandBuffer,
                skyboxLayerPipelineLayout,
                VK_SHADER_STAGE_VERTEX_BIT |
                    VK_SHADER_STAGE_FRAGMENT_BIT,
                0,
                sizeof(skyboxConstants),
                &skyboxConstants
            );
            vkCmdDraw(commandBuffer, 3, 1, 0, 0);
            vkCmdEndRenderPass(commandBuffer);

            VkImageMemoryBarrier layerBarrier{};
            layerBarrier.sType =
                VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            layerBarrier.oldLayout =
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            layerBarrier.newLayout =
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            layerBarrier.srcQueueFamilyIndex =
                VK_QUEUE_FAMILY_IGNORED;
            layerBarrier.dstQueueFamilyIndex =
                VK_QUEUE_FAMILY_IGNORED;
            layerBarrier.image = target.skyboxImage;
            layerBarrier.subresourceRange.aspectMask =
                VK_IMAGE_ASPECT_COLOR_BIT;
            layerBarrier.subresourceRange.baseMipLevel = 0;
            layerBarrier.subresourceRange.levelCount = 1;
            layerBarrier.subresourceRange.baseArrayLayer = 0;
            layerBarrier.subresourceRange.layerCount = 1;
            layerBarrier.srcAccessMask =
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            layerBarrier.dstAccessMask =
                VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(
                commandBuffer,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                0,
                0,
                nullptr,
                0,
                nullptr,
                1,
                &layerBarrier
            );
        }

        VkRenderPassBeginInfo renderPassInfo{};
        renderPassInfo.sType =
            VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        renderPassInfo.renderPass = renderPass_;
        renderPassInfo.framebuffer = target.framebuffer;
        renderPassInfo.renderArea.offset = {0, 0};
        renderPassInfo.renderArea.extent = {
            target.width,
            target.height
        };
        const bool transparentCameraBackground =
            useSkyboxLayer || cameraView.camera.clearColor.w <= 0.0;
        VkClearValue cameraClearValues[2]{};
        if(transparentCameraBackground){
            cameraClearValues[0].color.float32[0] = 0.0f;
            cameraClearValues[0].color.float32[1] = 0.0f;
            cameraClearValues[0].color.float32[2] = 0.0f;
            cameraClearValues[0].color.float32[3] = 0.0f;
        }else{
            cameraClearValues[0].color.float32[0] =
                static_cast<float>(cameraView.camera.clearColor.x);
            cameraClearValues[0].color.float32[1] =
                static_cast<float>(cameraView.camera.clearColor.y);
            cameraClearValues[0].color.float32[2] =
                static_cast<float>(cameraView.camera.clearColor.z);
            cameraClearValues[0].color.float32[3] =
                static_cast<float>(cameraView.camera.clearColor.w);
        }
        cameraClearValues[1] = clearValues[1];
        renderPassInfo.clearValueCount = 2;
        renderPassInfo.pClearValues = cameraClearValues;
        vkCmdBeginRenderPass(
            commandBuffer,
            &renderPassInfo,
            VK_SUBPASS_CONTENTS_INLINE
        );

        VkViewport viewport{};
        viewport.width = static_cast<float>(target.width);
        viewport.height = static_cast<float>(target.height);
        viewport.maxDepth = 1.0f;
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

        VkRect2D scissor{};
        scissor.extent = {target.width, target.height};
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

        if(useSkyboxLayer){
            ImageOpPushConstants compositePush{};
            compositePush.color[0] =
                static_cast<float>(cameraView.camera.clearColor.x);
            compositePush.color[1] =
                static_cast<float>(cameraView.camera.clearColor.y);
            compositePush.color[2] =
                static_cast<float>(cameraView.camera.clearColor.z);
            compositePush.color[3] =
                static_cast<float>(cameraView.camera.clearColor.w);
            vkCmdBindPipeline(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                imageGraphCompositePipeline_
            );
            vkCmdBindDescriptorSets(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                imageOpPipelineLayout_,
                0,
                1,
                &target.compositeSet,
                0,
                nullptr
            );
            vkCmdPushConstants(
                commandBuffer,
                imageOpPipelineLayout_,
                VK_SHADER_STAGE_FRAGMENT_BIT,
                0,
                sizeof(compositePush),
                &compositePush
            );
            vkCmdDraw(commandBuffer, 3, 1, 0, 0);
        }else{
            drawSkyboxBackground(
                commandBuffer,
                cameraView,
                skyboxResource,
                false,
                !transparentCameraBackground
            );
        }

        const uint32_t dynamicOffset = static_cast<uint32_t>(
            cameraUniformStride_ * cameraIndex
        );
        vkCmdBindDescriptorSets(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            pipelineLayout_,
            0,
            1,
            &descriptorSets_[currentFrame_],
            1,
            &dynamicOffset
        );

        for(const RenderItem& item : items){
            const std::size_t shaderIndex = item.shaderIndex;
            if(shaderIndex >= shaderPipelines_.size() ||
               item.gpuMesh == nullptr ||
               item.gpuMesh->subMeshes.empty()){
                continue;
            }

            const bool skinned =
                item.skinned &&
                item.skinSet != VK_NULL_HANDLE &&
                shaderIndex < skinnedShaderPipelines_.size() &&
                skinnedShaderPipelines_[shaderIndex] != VK_NULL_HANDLE;
            const VkPipeline pipeline = skinned
                ? skinnedShaderPipelines_[shaderIndex]
                : shaderPipelines_[shaderIndex];
            if(pipeline == VK_NULL_HANDLE){
                continue;
            }

            vkCmdBindPipeline(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                pipeline
            );
            const VkPipelineLayout drawLayout = skinned
                ? skinnedPipelineLayout_
                : pipelineLayout_;

            if(skinned){
                vkCmdBindDescriptorSets(
                    commandBuffer,
                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                    skinnedPipelineLayout_,
                    1,
                    1,
                    &item.skinSet,
                    0,
                    nullptr
                );
                const VkBuffer vertexBuffers[] = {
                    item.gpuMesh->vertexBuffer,
                    item.gpuMesh->rangeBuffer
                };
                const VkDeviceSize offsets[] = {0, 0};
                vkCmdBindVertexBuffers(
                    commandBuffer,
                    0,
                    2,
                    vertexBuffers,
                    offsets
                );
            }else{
                const VkBuffer vertexBuffers[] = {
                    item.gpuMesh->vertexBuffer
                };
                const VkDeviceSize offsets[] = {0};
                vkCmdBindVertexBuffers(
                    commandBuffer,
                    0,
                    1,
                    vertexBuffers,
                    offsets
                );
            }
            vkCmdBindIndexBuffer(
                commandBuffer,
                item.gpuMesh->indexBuffer,
                0,
                VK_INDEX_TYPE_UINT32
            );

            for(const GpuSubMesh& subMesh : item.gpuMesh->subMeshes){
                if(subMesh.indexCount == 0 || subMesh.transparent){
                    continue;
                }

                PushConstants pushConstants{};
                pushConstants.model = item.model;
                pushConstants.color = subMesh.baseColor;
                pushConstants.material = glm::ivec4(
                    static_cast<int>(subMesh.albedoIndex),
                    static_cast<int>(subMesh.normalIndex),
                    static_cast<int>(subMesh.ormIndex),
                    0
                );
                pushConstants.materialParams = glm::vec4(
                    subMesh.metallic,
                    subMesh.roughness,
                    subMesh.normalScale,
                    subMesh.alphaCutoff
                );
                pushConstants.reflectionColor = glm::vec4(
                    subMesh.reflectionColor,
                    1.0f
                );
                vkCmdPushConstants(
                    commandBuffer,
                    drawLayout,
                    VK_SHADER_STAGE_VERTEX_BIT |
                        VK_SHADER_STAGE_FRAGMENT_BIT,
                    0,
                    sizeof(PushConstants),
                    &pushConstants
                );
                vkCmdDrawIndexed(
                    commandBuffer,
                    subMesh.indexCount,
                    1,
                    subMesh.firstIndex,
                    0,
                    0
                );
            }
        }

        vkCmdEndRenderPass(commandBuffer);
        transitionColorToShaderRead(target.image);
    }

    const auto findOperation = [&](int nodeIndex)
        -> const ImageGraphOperation*{
        for(const ImageGraphOperation& operation : imageGraphOperations_){
            if(operation.nodeIndex == nodeIndex){
                return &operation;
            }
        }
        return nullptr;
    };

    const auto renderOperationNode = [&](int nodeIndex){
        const ImageGraphOperation* operation = findOperation(nodeIndex);
        if(operation == nullptr){
            return;
        }
        const PipelineMappingNode& node =
            pipelineMappingGraph_.nodes[static_cast<std::size_t>(nodeIndex)];
        const PipelineMappingNodeKind kind = effectiveMappingNodeKind(node);

        ImageOpPushConstants push{};
        push.color[0] = node.color[0];
        push.color[1] = node.color[1];
        push.color[2] = node.color[2];
        push.color[3] = node.color[3];
        push.factor = node.factor;
        switch(kind){
            case PipelineMappingNodeKind::Invert:
                push.op = 0;
                break;
            case PipelineMappingNodeKind::Blend:
                push.op = 1;
                break;
            case PipelineMappingNodeKind::Split:
                push.op = 2;
                break;
            case PipelineMappingNodeKind::Copy:
                push.op = 3;
                break;
            case PipelineMappingNodeKind::ColorSource:
                push.op = 4;
                break;
            case PipelineMappingNodeKind::ImageSource:
                push.op = 5;
                break;
            default:
                push.op = 3;
                break;
        }

        for(const ImageGraphOutput& output : imageGraphOutputs_){
            if(output.nodeIndex != nodeIndex ||
               output.cameraIndex >= 0 ||
               output.framebuffer == VK_NULL_HANDLE){
                continue;
            }
            ImageOpPushConstants outputPush = push;
            if(kind == PipelineMappingNodeKind::Split){
                outputPush.channel = output.port == "r"
                    ? 0
                    : (output.port == "g" ? 1 : 2);
            }

            VkRenderPassBeginInfo renderPassInfo{};
            renderPassInfo.sType =
                VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
            renderPassInfo.renderPass = imageToolRenderPass_;
            renderPassInfo.framebuffer = output.framebuffer;
            renderPassInfo.renderArea.offset = {0, 0};
            renderPassInfo.renderArea.extent = {
                output.width,
                output.height
            };
            vkCmdBeginRenderPass(
                commandBuffer,
                &renderPassInfo,
                VK_SUBPASS_CONTENTS_INLINE
            );

            VkViewport viewport{};
            viewport.width = static_cast<float>(output.width);
            viewport.height = static_cast<float>(output.height);
            viewport.maxDepth = 1.0f;
            vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
            VkRect2D scissor{};
            scissor.extent = {output.width, output.height};
            vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

            vkCmdBindPipeline(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                imageToolPipeline_
            );
            vkCmdBindDescriptorSets(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                imageOpPipelineLayout_,
                0,
                1,
                &operation->descriptorSet,
                0,
                nullptr
            );
            vkCmdPushConstants(
                commandBuffer,
                imageOpPipelineLayout_,
                VK_SHADER_STAGE_FRAGMENT_BIT,
                0,
                sizeof(ImageOpPushConstants),
                &outputPush
            );
            vkCmdDraw(commandBuffer, 3, 1, 0, 0);
            vkCmdEndRenderPass(commandBuffer);
            transitionColorToShaderRead(output.image);
        }
    };

    bool renderedAnyOperation = false;
    for(const int nodeIndex : pipelineMappingGraph_.order){
        if(nodeIndex >= 0 &&
           static_cast<std::size_t>(nodeIndex) <
               pipelineMappingGraph_.nodes.size()){
            renderOperationNode(nodeIndex);
            renderedAnyOperation = true;
        }
    }
    if(!renderedAnyOperation ||
       pipelineMappingGraph_.order.size() !=
           pipelineMappingGraph_.nodes.size()){
        for(std::size_t nodeIndex = 0;
            nodeIndex < pipelineMappingGraph_.nodes.size();
            ++nodeIndex){
            renderOperationNode(static_cast<int>(nodeIndex));
        }
    }

    // Clear the swapchain, then draw the final image of each Canvas stretched
    // into its normalized rectangle.
    VkRenderPassBeginInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    renderPassInfo.renderPass = renderPass_;
    renderPassInfo.framebuffer = framebuffers_[imageIndex];
    renderPassInfo.renderArea.offset = {0, 0};
    renderPassInfo.renderArea.extent = swapchainExtent_;
    renderPassInfo.clearValueCount = 2;
    renderPassInfo.pClearValues = clearValues;
    vkCmdBeginRenderPass(
        commandBuffer,
        &renderPassInfo,
        VK_SUBPASS_CONTENTS_INLINE
    );

    vkCmdBindPipeline(
        commandBuffer,
        VK_PIPELINE_BIND_POINT_GRAPHICS,
        canvasDisplayPipeline_
    );
    const int swapWidth = static_cast<int>(swapchainExtent_.width);
    const int swapHeight = static_cast<int>(swapchainExtent_.height);
    for(const ImageGraphCanvasDraw& draw : imageGraphCanvasDraws_){
        if(draw.canvasIndex < 0 ||
           static_cast<std::size_t>(draw.canvasIndex) >= canvases.size()){
            continue;
        }
        const glm::vec4 normalized = canvases[
            static_cast<std::size_t>(draw.canvasIndex)
        ].rect;
        const int rectX = std::clamp(
            static_cast<int>(std::lround(normalized.x * swapWidth)),
            0,
            swapWidth
        );
        const int rectY = std::clamp(
            static_cast<int>(std::lround(normalized.y * swapHeight)),
            0,
            swapHeight
        );
        const int rectWidth = std::clamp(
            static_cast<int>(std::lround(normalized.z * swapWidth)),
            0,
            swapWidth - rectX
        );
        const int rectHeight = std::clamp(
            static_cast<int>(std::lround(normalized.w * swapHeight)),
            0,
            swapHeight - rectY
        );
        if(rectWidth <= 0 || rectHeight <= 0){
            continue;
        }

        VkViewport viewport{};
        viewport.x = static_cast<float>(rectX);
        viewport.y = static_cast<float>(rectY);
        viewport.width = static_cast<float>(rectWidth);
        viewport.height = static_cast<float>(rectHeight);
        viewport.maxDepth = 1.0f;
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
        VkRect2D scissor{};
        scissor.offset = {rectX, rectY};
        scissor.extent = {
            static_cast<uint32_t>(rectWidth),
            static_cast<uint32_t>(rectHeight)
        };
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

        vkCmdBindDescriptorSets(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            imageOpPipelineLayout_,
            0,
            1,
            &draw.descriptorSet,
            0,
            nullptr
        );
        ImageOpPushConstants push{};
        push.op = 3;
        vkCmdPushConstants(
            commandBuffer,
            imageOpPipelineLayout_,
            VK_SHADER_STAGE_FRAGMENT_BIT,
            0,
            sizeof(ImageOpPushConstants),
            &push
        );
        vkCmdDraw(commandBuffer, 3, 1, 0, 0);
    }
    vkCmdEndRenderPass(commandBuffer);

    // UI rects and the ImGui overlay use the composite render pass. The OIT
    // accumulation comes from a separate pass and is intentionally skipped on
    // the image-graph path.
    recordOitComposite(commandBuffer, imageIndex, uiRects, false);
    checkVk(vkEndCommandBuffer(commandBuffer), "vkEndCommandBuffer");
}

void Engine::Impl::cleanup(){
    audioSystem_.stop();
    audioInitialized_ = false;
    if(device_ != VK_NULL_HANDLE){
        vkDeviceWaitIdle(device_);

        destroySyncObjects();

        destroyMeshCache();

        if(descriptorPool_ != VK_NULL_HANDLE){
            vkDestroyDescriptorPool(device_, descriptorPool_, nullptr);
            descriptorPool_ = VK_NULL_HANDLE;
        }

        destroySkyboxResources();
        destroySkyboxPipelines();

        destroyImageGraphPlanResources();
        destroyImageGraphPipelines();

        destroyTextures();

        destroyRayTracingResources();
        destroyOitResources();

        destroyFrameUniformBuffers();

        destroySkinResources();

        for(VkPipeline pipeline : shaderPipelines_){
            if(pipeline != VK_NULL_HANDLE){
                vkDestroyPipeline(device_, pipeline, nullptr);
            }
        }
        shaderPipelines_.clear();

        for(VkPipeline pipeline : transparentShaderPipelines_){
            if(pipeline != VK_NULL_HANDLE){
                vkDestroyPipeline(device_, pipeline, nullptr);
            }
        }
        transparentShaderPipelines_.clear();

        for(VkPipeline pipeline : transparentBackShaderPipelines_){
            if(pipeline != VK_NULL_HANDLE){
                vkDestroyPipeline(device_, pipeline, nullptr);
            }
        }
        transparentBackShaderPipelines_.clear();

        for(VkPipeline pipeline : skinnedShaderPipelines_){
            if(pipeline != VK_NULL_HANDLE){
                vkDestroyPipeline(device_, pipeline, nullptr);
            }
        }
        skinnedShaderPipelines_.clear();

        for(VkPipeline pipeline : skinnedTransparentShaderPipelines_){
            if(pipeline != VK_NULL_HANDLE){
                vkDestroyPipeline(device_, pipeline, nullptr);
            }
        }
        skinnedTransparentShaderPipelines_.clear();

        for(VkPipeline pipeline : skinnedTransparentBackShaderPipelines_){
            if(pipeline != VK_NULL_HANDLE){
                vkDestroyPipeline(device_, pipeline, nullptr);
            }
        }
        skinnedTransparentBackShaderPipelines_.clear();

        if(pipelineLayout_ != VK_NULL_HANDLE){
            vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr);
            pipelineLayout_ = VK_NULL_HANDLE;
        }

        if(skinnedPipelineLayout_ != VK_NULL_HANDLE){
            vkDestroyPipelineLayout(device_, skinnedPipelineLayout_, nullptr);
            skinnedPipelineLayout_ = VK_NULL_HANDLE;
        }

        if(descriptorSetLayout_ != VK_NULL_HANDLE){
            vkDestroyDescriptorSetLayout(device_, descriptorSetLayout_, nullptr);
            descriptorSetLayout_ = VK_NULL_HANDLE;
        }

        if(skinDescriptorSetLayout_ != VK_NULL_HANDLE){
            vkDestroyDescriptorSetLayout(device_, skinDescriptorSetLayout_, nullptr);
            skinDescriptorSetLayout_ = VK_NULL_HANDLE;
        }

        cleanupSwapchain();

        if(renderPass_ != VK_NULL_HANDLE){
            vkDestroyRenderPass(device_, renderPass_, nullptr);
            renderPass_ = VK_NULL_HANDLE;
        }

        if(commandPool_ != VK_NULL_HANDLE){
            vkDestroyCommandPool(device_, commandPool_, nullptr);
            commandPool_ = VK_NULL_HANDLE;
        }

        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }

    if(debugMessenger_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE){
        const auto destroyMessenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT")
        );

        if(destroyMessenger != nullptr){
            destroyMessenger(instance_, debugMessenger_, nullptr);
        }

        debugMessenger_ = VK_NULL_HANDLE;
    }

    if(surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE){
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
    }

    if(instance_ != VK_NULL_HANDLE){
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }

    if(window_ != nullptr){
        glfwDestroyWindow(window_);
        window_ = nullptr;
    }

    if(glfwInitialized_){
        glfwTerminate();
        glfwInitialized_ = false;
    }
}

void Engine::Impl::render(){

    if(shouldClose()){
        return;
    }

    int framebufferWidth = 0;
    int framebufferHeight = 0;
    glfwGetFramebufferSize(window_, &framebufferWidth, &framebufferHeight);

    if(framebufferWidth == 0 || framebufferHeight == 0){
        return;
    }

    const bool framebufferResized =
        static_cast<uint32_t>(framebufferWidth) != swapchainExtent_.width ||
        static_cast<uint32_t>(framebufferHeight) != swapchainExtent_.height;

    if(framebufferResized){
        recreateSwapchain();

        if(swapchain_ == VK_NULL_HANDLE){
            return;
        }
    }

    std::vector<RenderItem> items;
    items.reserve(16);

    std::vector<CameraView> cameras;
    cameras.reserve(4);

    std::vector<LightView> lights;
    lights.reserve(4);

    std::unique_lock<std::recursive_mutex> sceneLock(*sceneMutex_);

    renderObjectsRecursive(rootObject_);
    render2DRecursive(root2D_);

    collectRenderItems(rootObject_, glm::mat4(1.0f), items, cameras, lights);

    if(previewCamera_ != nullptr){
        if(ignoreSceneCameras_){
            cameras.clear();
        }

        if(GraphicPipeInputProp* pipeProp =
               dynamic_cast<GraphicPipeInputProp*>(previewCamera_)){
            if(pipeProp->pipe != nullptr){
                pipeProp->pipe->bindInput(previewCamera_);
            }
        }

        if(CameraProp* cameraProp = dynamic_cast<CameraProp*>(previewCamera_)){
            CameraView previewView{};
            previewView.camera = cameraProp->camera;
            previewView.worldMatrix = toMatrix(previewCamera_->transform);
            previewView.object = previewCamera_;
            previewView.hidden = previewCamera_->hidden;
            previewView.rayTracingPipeline = resolveRayTracingPipeline(
                previewView.camera.raytracingShader
            );
        cameras.push_back(previewView);
        }
    }

    std::vector<CanvasView> canvases;
    canvases.reserve(4);
    collectCanvases(root2D_, canvases);

    std::vector<UiRect> uiRects;
    uiRects.reserve(8);
    collectUiRects(root2D_, uiRects);
    std::stable_sort(
        uiRects.begin(),
        uiRects.end(),
        [](const UiRect& left, const UiRect& right){
            return left.z < right.z;
        }
    );

    std::stable_sort(
        canvases.begin(),
        canvases.end(),
        [](const CanvasView& left, const CanvasView& right){
            return left.z < right.z;
        }
    );

    // Project-space cameras/UI/canvases are normalized to the full window.
    // Map them into an optional content sub-rectangle (used when the editor's
    // Game dock runs the real project state in-process).
    for(CameraView& cameraView : cameras){
        cameraView.viewport = contentViewport_;
    }
    for(UiRect& item : uiRects){
        const glm::vec4 rect = item.rect;
        item.rect = glm::vec4(
            contentViewport_.x + rect.x * contentViewport_.z,
            contentViewport_.y + rect.y * contentViewport_.w,
            rect.z * contentViewport_.z,
            rect.w * contentViewport_.w
        );
    }
    for(CanvasView& canvas : canvases){
        const glm::vec4 rect = canvas.rect;
        canvas.rect = glm::vec4(
            contentViewport_.x + rect.x * contentViewport_.z,
            contentViewport_.y + rect.y * contentViewport_.w,
            rect.z * contentViewport_.z,
            rect.w * contentViewport_.w
        );
    }

    for(const CanvasView& canvas : canvases){
        if(canvas.camera == nullptr){
            continue;
        }

        for(CameraView& cameraView : cameras){
            if(cameraView.object == canvas.camera){
                cameraView.viewport = canvas.rect;
                cameraView.renderOrder = canvas.z;
                break;
            }
        }
    }

    // The validated editor/generated mapping graph overrides the legacy
    // GraphicPipe mapping. It references existing objects and never creates a
    // camera; image links fill the target canvas rectangle (a mismatch is
    // stretched to that target).
    for(const PipelineMappingLink& link : pipelineMappingGraph_.links){
        if(!link.dynamic || link.kind != PipelineMappingPortKind::Image){
            continue;
        }
        if(link.from < 0 || link.to < 0 ||
           static_cast<std::size_t>(link.from) >= pipelineMappingGraph_.nodes.size() ||
           static_cast<std::size_t>(link.to) >= pipelineMappingGraph_.nodes.size()){
            continue;
        }
        BasicObject* sourceObject =
            pipelineMappingGraph_.nodes[static_cast<std::size_t>(link.from)].object3D;
        BasicObject2D* targetObject =
            pipelineMappingGraph_.nodes[static_cast<std::size_t>(link.to)].object2D;
        if(sourceObject == nullptr || targetObject == nullptr){
            continue;
        }
        for(CameraView& cameraView : cameras){
            if(cameraView.object != sourceObject){
                continue;
            }
            for(const CanvasView& canvas : canvases){
                if(canvas.canvasObject != targetObject){
                    continue;
                }
                cameraView.viewport = canvas.rect;
                cameraView.renderOrder = canvas.z;
                break;
            }
            break;
        }
    }

    // Integer property pipes feed camera IO inputs. The renderer resolves the
    // source canvas's actual pixel width/height and uses the resulting target
    // aspect for the camera image; the image-link target canvas then stretches
    // it into its rectangle when the sizes differ.
    for(const PipelineMappingLink& link : pipelineMappingGraph_.links){
        if(link.dynamic || link.kind != PipelineMappingPortKind::Integer){
            continue;
        }
        if(link.from < 0 || link.to < 0 ||
           static_cast<std::size_t>(link.from) >= pipelineMappingGraph_.nodes.size() ||
           static_cast<std::size_t>(link.to) >= pipelineMappingGraph_.nodes.size()){
            continue;
        }
        const PipelineMappingNode& sourceNode =
            pipelineMappingGraph_.nodes[static_cast<std::size_t>(link.from)];
        const PipelineMappingNodeKind sourceKind =
            effectiveMappingNodeKind(sourceNode);
        const bool canvasSource =
            link.fromPort == "actualWidth" ||
            link.fromPort == "actualHeight";
        const bool valueSource =
            sourceKind == PipelineMappingNodeKind::ValueSource &&
            link.fromPort == "value";
        if(!canvasSource && !valueSource){
            continue;
        }
        BasicObject2D* sourceCanvas = sourceNode.object2D;
        BasicObject* targetCamera =
            pipelineMappingGraph_.nodes[static_cast<std::size_t>(link.to)].object3D;
        if(targetCamera == nullptr){
            continue;
        }

        int value = 0;
        if(valueSource){
            value = sourceNode.value;
        }else{
            if(sourceCanvas == nullptr){
                continue;
            }
            for(const CanvasView& canvas : canvases){
                if(canvas.canvasObject != sourceCanvas){
                    continue;
                }
                if(link.fromPort == "actualWidth"){
                    value = static_cast<int>(std::lround(
                        canvas.rect.z * static_cast<float>(swapchainExtent_.width)
                    ));
                }else{
                    value = static_cast<int>(std::lround(
                        canvas.rect.w * static_cast<float>(swapchainExtent_.height)
                    ));
                }
                break;
            }
        }
        if(value <= 0){
            continue;
        }

        for(CameraView& cameraView : cameras){
            if(cameraView.object != targetCamera){
                continue;
            }
            if(link.toPort == "targetWidth"){
                cameraView.targetWidth = value;
            }else if(link.toPort == "targetHeight"){
                cameraView.targetHeight = value;
            }
            break;
        }
    }

    for(CameraView& cameraView : cameras){
        if(cameraView.targetWidth > 0 && cameraView.targetHeight > 0){
            cameraView.sourceAspect =
                static_cast<float>(cameraView.targetWidth) /
                static_cast<float>(cameraView.targetHeight);
        }
    }

    if(!canvases.empty()){
        std::stable_sort(
            cameras.begin(),
            cameras.end(),
            [](const CameraView& left, const CameraView& right){
                return left.renderOrder < right.renderOrder;
            }
        );
    }

    if(cameras.empty()){
        Camera fallbackCamera;
        fallbackCamera.farPlane = 100.0;

        CameraView fallbackView{};
        fallbackView.camera = fallbackCamera;
        fallbackView.worldMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, 4.0f));
        fallbackView.viewport = contentViewport_;
        fallbackView.rayTracingPipeline = rtPipeline_;
        cameras.push_back(fallbackView);

        if(!warnedNoCamera_){
            std::fprintf(stderr, "[engine] no camera in the scene; using the default camera\n");
            warnedNoCamera_ = true;
        }
    }

    for(std::size_t index = 0; index < cameras.size(); ++index){
        cameras[index].uniformIndex = static_cast<uint32_t>(index);
    }

    const bool useImageGraph = mappingGraphUsesImageTools();
    std::vector<CameraView> rasterCameras;
    std::vector<CameraView> rayTracingCameras;
    if(!useImageGraph){
        for(const CameraView& cameraView : cameras){
            if(cameraView.camera.rayTracing){
                rayTracingCameras.push_back(cameraView);
            }else{
                rasterCameras.push_back(cameraView);
            }
        }
    }

    std::vector<GpuLight> gpuLights;
    gpuLights.reserve(std::min(lights.size(), static_cast<size_t>(kMaxLights)));

    for(const LightView& lightView : lights){
        if(gpuLights.size() >= kMaxLights){
            break;
        }

        GpuLight gpuLight{};

        if(lightView.light.type == LightType::Point){
            gpuLight.positionOrDirection = glm::vec4(
                lightView.worldMatrix[3].x,
                lightView.worldMatrix[3].y,
                lightView.worldMatrix[3].z,
                1.0f
            );
            gpuLight.params = glm::vec4(static_cast<float>(lightView.light.range), 0.0f, 0.0f, 0.0f);
        }else{
            glm::vec3 direction = glm::mat3(lightView.worldMatrix) * glm::vec3(0.0f, 0.0f, 1.0f);
            const float directionLength = glm::length(direction);

            if(directionLength > 1.0e-6f){
                direction /= directionLength;
            }else{
                direction = glm::vec3(0.0f, 1.0f, 0.0f);
            }

            gpuLight.positionOrDirection = glm::vec4(direction, 0.0f);
            gpuLight.params = glm::vec4(0.0f);
        }

        gpuLight.colorAndIntensity = glm::vec4(
            static_cast<float>(lightView.light.color.x),
            static_cast<float>(lightView.light.color.y),
            static_cast<float>(lightView.light.color.z),
            static_cast<float>(lightView.light.intensity)
        );

        gpuLights.push_back(gpuLight);
    }

    if(lights.size() > static_cast<size_t>(kMaxLights) && !warnedTooManyLights_){
        std::fprintf(stderr, "[engine] more than %u lights in the scene; extra lights are ignored\n", kMaxLights);
        warnedTooManyLights_ = true;
    }

    for(RenderItem& item : items){
        item.gpuMesh = &ensureMesh(item.object);
        item.skinned = false;
        item.skinSet = VK_NULL_HANDLE;

        const GpuMesh* gpuMesh = item.gpuMesh;

        if(gpuMesh == nullptr || !gpuMesh->skinned){
            continue;
        }

        const bool shaderSupportsSkinning =
            item.shaderIndex < shaders_.size() &&
            shaders_[item.shaderIndex].hasSkinning() &&
            item.shaderIndex < skinnedShaderPipelines_.size() &&
            skinnedShaderPipelines_[item.shaderIndex] != VK_NULL_HANDLE;

        if(!shaderSupportsSkinning){
            if(item.shaderIndex < shaders_.size() &&
               warnedUnskinnedShaders_.insert(item.shaderIndex).second){
                std::fprintf(
                    stderr,
                    "[engine] shader '%s' has no skinning variant; skinned meshes using it are drawn in bind pose\n",
                    shaders_[item.shaderIndex].name.c_str()
                );
            }

            continue;
        }

        MeshProp* meshProp = dynamic_cast<MeshProp*>(item.object);
        AnimatorProp* animator = dynamic_cast<AnimatorProp*>(item.object);
        const std::vector<glm::mat4>* palette = nullptr;

        if(animator != nullptr && meshProp != nullptr){
            palette = animationRuntime_.findPalette(
                animator,
                &meshProp->mesh,
                meshProp->mesh.revision
            );
        }

        if(palette == nullptr || palette->empty()){
            palette = &gpuMesh->restPalette;
        }

        if(palette == nullptr || palette->empty()){
            continue;
        }

        item.skinned = true;
        item.skinPalette = *palette;
    }


    if(!useImageGraph && !rayTracingCameras.empty()){
        if(hardwareRayTracingAvailable_ &&
           rtHardwarePipeline_ != VK_NULL_HANDLE){
            // The acceleration structures and their host-visible build
            // inputs are single-buffered. Finish previous GPU work before
            // rewriting them.
            checkVk(
                vkDeviceWaitIdle(device_),
                "vkDeviceWaitIdle(RT hardware)"
            );
        }
        buildRayTracingScene(items);
    }

    sceneLock.unlock();

    ensureCameraUniformCapacity(static_cast<uint32_t>(cameras.size()));

    std::vector<VkDeviceSize> paletteOffsets(items.size(), 0);
    std::vector<size_t> skinnedItems;

    if(useImageGraph || !rasterCameras.empty()){
        VkDeviceSize paletteBytes = 0;

        for(size_t itemIndex = 0; itemIndex < items.size(); ++itemIndex){
            const RenderItem& item = items[itemIndex];

            if(!item.skinned || item.skinPalette.empty() || item.gpuMesh == nullptr){
                continue;
            }

            paletteBytes = alignUp(paletteBytes, skinPaletteAlignment_);
            paletteOffsets[itemIndex] = paletteBytes;
            paletteBytes += static_cast<VkDeviceSize>(item.skinPalette.size()) * sizeof(glm::mat4);
            skinnedItems.push_back(itemIndex);
        }

        if(!skinnedItems.empty()){
            ensureSkinCapacity(paletteBytes, static_cast<uint32_t>(skinnedItems.size()));
        }
    }

    ensureCameraSkyboxResources(cameras);

    std::vector<CameraUniform> cameraUniforms;
    cameraUniforms.reserve(cameras.size());

    for(CameraView& cameraView : cameras){
        const Camera& camera = cameraView.camera;
        const float viewportWidth = std::max(cameraView.viewport.z, 1.0e-4f);
        const float viewportHeight = std::max(cameraView.viewport.w, 1.0e-4f);
        const float viewportAspect =
            (viewportWidth * static_cast<float>(swapchainExtent_.width)) /
            (viewportHeight * static_cast<float>(swapchainExtent_.height));
        const float aspect = cameraView.sourceAspect > 0.0f
            ? cameraView.sourceAspect
            : viewportAspect;
        const glm::mat4 viewMatrix = glm::inverse(cameraView.worldMatrix);
        const glm::vec3 cameraPosition(
            cameraView.worldMatrix[3].x,
            cameraView.worldMatrix[3].y,
            cameraView.worldMatrix[3].z
        );

        glm::mat4 projection = glm::perspective(
            static_cast<float>(camera.fov),
            aspect,
            static_cast<float>(camera.nearPlane),
            static_cast<float>(camera.farPlane)
        );

        // Vulkan clip space has Y pointing down.
        projection[1][1] *= -1.0f;

        CameraUniform cameraUniform{};
        cameraUniform.viewProjection = projection * viewMatrix;
        cameraUniform.cameraPosition = glm::vec4(cameraPosition, 1.0f);
        const GpuSkyboxResource* skyboxResource = findSkyboxResource(
            camera.skyboxMode,
            camera.skybox
        );
        glm::vec3 skyboxAmbient(
            static_cast<float>(camera.clearColor.x),
            static_cast<float>(camera.clearColor.y),
            static_cast<float>(camera.clearColor.z)
        );
        if(skyboxResource != nullptr && skyboxResource->valid){
            if(camera.skyboxMode == SkyboxMode::Cubemap){
                skyboxAmbient = skyboxResource->averageColor;
            }else if(camera.skyboxMode == SkyboxMode::Shader){
                skyboxAmbient = computeShaderSkyboxAmbient(
                    cameraView,
                    *skyboxResource
                );
            }
        }
        cameraUniform.skyboxAmbient = glm::vec4(
            skyboxAmbient,
            0.0f
        );
        cameraView.viewProjection = cameraUniform.viewProjection;
        cameraUniforms.push_back(cameraUniform);
    }

    for(CameraView& cameraView : rasterCameras){
        if(cameraView.uniformIndex < cameras.size()){
            cameraView.viewProjection =
                cameras[cameraView.uniformIndex].viewProjection;
        }
    }
    for(CameraView& cameraView : rayTracingCameras){
        if(cameraView.uniformIndex < cameras.size()){
            cameraView.viewProjection =
                cameras[cameraView.uniformIndex].viewProjection;
        }
    }

    bool imageGraphActive = false;
    if(useImageGraph){
        imageGraphActive = ensureImageGraphResources(cameras, canvases);
    }

    // Rasterized cameras draw depth-tested particles in the forward pass.
    // Ray-traced and image-graph outputs have no shared depth buffer, so their
    // billboards keep the projected overlay path.
    if(imageGraphActive){
        collectParticle3DQuads(
            rootObject_, glm::mat4(1.0f), cameras, uiRects
        );
    }else if(!rayTracingCameras.empty()){
        collectParticle3DQuads(
            rootObject_, glm::mat4(1.0f), rayTracingCameras, uiRects
        );
    }
    std::stable_sort(
        uiRects.begin(),
        uiRects.end(),
        [](const UiRect& left, const UiRect& right){
            return left.z < right.z;
        }
    );

    checkVk(
        vkWaitForFences(device_, 1, &inFlightFences_[currentFrame_], VK_TRUE, std::numeric_limits<uint64_t>::max()),
        "vkWaitForFences"
    );

    buildParticle3DBatches();

    uint32_t imageIndex = 0;
    const VkResult acquireResult = vkAcquireNextImageKHR(
        device_,
        swapchain_,
        std::numeric_limits<uint64_t>::max(),
        imageAvailableSemaphores_[currentFrame_],
        VK_NULL_HANDLE,
        &imageIndex
    );

    if(acquireResult == VK_ERROR_OUT_OF_DATE_KHR){
        recreateSwapchain();
        return;
    }

    if(acquireResult != VK_SUCCESS && acquireResult != VK_SUBOPTIMAL_KHR){
        checkVk(acquireResult, "vkAcquireNextImageKHR");
    }

    checkVk(vkResetFences(device_, 1, &inFlightFences_[currentFrame_]), "vkResetFences");
    checkVk(vkResetCommandBuffer(commandBuffers_[currentFrame_], 0), "vkResetCommandBuffer");

    updateCameraUniforms(currentFrame_, cameraUniforms);
    updateLightUniform(currentFrame_, gpuLights);

    if((useImageGraph || !rasterCameras.empty()) &&
       !skinnedItems.empty()){
        prepareSkinFrame(items, paletteOffsets, skinnedItems);
    }

    const bool useMixedRt =
        !imageGraphActive && !useImageGraph && !rayTracingCameras.empty();

    if(imageGraphActive){
        recordImageGraphCommandBuffer(
            commandBuffers_[currentFrame_],
            imageIndex,
            items,
            cameras,
            canvases,
            uiRects
        );
    }else if(useMixedRt){
        checkVk(
            vkResetCommandBuffer(rtCommandBuffers_[currentFrame_], 0),
            "vkResetCommandBuffer(RT)"
        );
        recordCommandBuffer(
            commandBuffers_[currentFrame_],
            imageIndex,
            items,
            rasterCameras,
            uiRects,
            false,
            rayTracingCameras
        );
        recordRayTracingCommandBuffer(
            rtCommandBuffers_[currentFrame_],
            imageIndex,
            rayTracingCameras,
            uiRects,
            !rasterCameras.empty()
        );
    }else{
        recordCommandBuffer(
            commandBuffers_[currentFrame_],
            imageIndex,
            items,
            cameras,
            uiRects
        );
    }

    const VkSemaphore waitSemaphores[] = {imageAvailableSemaphores_[currentFrame_]};
    const VkPipelineStageFlags waitStages[] = {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = waitSemaphores;
    submitInfo.pWaitDstStageMask = waitStages;
    const VkCommandBuffer submitBuffers[] = {
        commandBuffers_[currentFrame_],
        rtCommandBuffers_[currentFrame_]
    };
    submitInfo.commandBufferCount = useMixedRt ? 2 : 1;
    submitInfo.pCommandBuffers = submitBuffers;

    const VkSemaphore signalSemaphores[] = {renderFinishedSemaphores_[imageIndex]};
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = signalSemaphores;

    checkVk(vkQueueSubmit(graphicsQueue_, 1, &submitInfo, inFlightFences_[currentFrame_]), "vkQueueSubmit");

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = signalSemaphores;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &swapchain_;
    presentInfo.pImageIndices = &imageIndex;

    const VkResult presentResult = vkQueuePresentKHR(graphicsQueue_, &presentInfo);

    if(presentResult == VK_ERROR_OUT_OF_DATE_KHR || presentResult == VK_SUBOPTIMAL_KHR){
        recreateSwapchain();
        return;
    }

    checkVk(presentResult, "vkQueuePresentKHR");

    currentFrame_ = (currentFrame_ + 1) % kFramesInFlight;
}

void Engine::Impl::updateCameraUniforms(uint32_t frameIndex, const std::vector<CameraUniform>& uniforms){
    if(uniforms.size() > static_cast<size_t>(cameraUniformCapacity_)){
        throw std::runtime_error("Camera uniform capacity exceeded");
    }

    char* destination = static_cast<char*>(cameraUniformMapped_[frameIndex]);

    for(size_t index = 0; index < uniforms.size(); ++index){
        const VkDeviceSize offset = cameraUniformStride_ * static_cast<VkDeviceSize>(index);
        std::memcpy(destination + offset, &uniforms[index], sizeof(CameraUniform));
    }
}

void Engine::Impl::updateLightUniform(uint32_t frameIndex, const std::vector<GpuLight>& lights){
    LightUniform lightUniform{};

    const size_t count = std::min(lights.size(), static_cast<size_t>(kMaxLights));
    lightUniform.lightCount = glm::vec4(static_cast<float>(count), 0.0f, 0.0f, 0.0f);

    for(size_t index = 0; index < count; ++index){
        lightUniform.lights[index] = lights[index];
    }

    std::memcpy(lightMapped_[frameIndex], &lightUniform, sizeof(LightUniform));
}

void Engine::Impl::recordCommandBuffer(
    VkCommandBuffer commandBuffer,
    uint32_t imageIndex,
    const std::vector<RenderItem>& items,
    const std::vector<CameraView>& cameras,
    const std::vector<UiRect>& uiRects,
    bool drawUi,
    const std::vector<CameraView>& backgroundCameras
){
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;

    checkVk(vkBeginCommandBuffer(commandBuffer, &beginInfo), "vkBeginCommandBuffer");

    VkClearValue clearValues[2]{};
    clearValues[0].color.float32[0] = 0.0f;
    clearValues[0].color.float32[1] = 0.0f;
    clearValues[0].color.float32[2] = 0.0f;
    clearValues[0].color.float32[3] = 1.0f;
    clearValues[1].depthStencil.depth = 1.0f;
    clearValues[1].depthStencil.stencil = 0;

    VkRenderPassBeginInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    renderPassInfo.renderPass = renderPass_;
    renderPassInfo.framebuffer = framebuffers_[imageIndex];
    renderPassInfo.renderArea.offset = {0, 0};
    renderPassInfo.renderArea.extent = swapchainExtent_;
    renderPassInfo.clearValueCount = 2;
    renderPassInfo.pClearValues = clearValues;

    vkCmdBeginRenderPass(commandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width = static_cast<float>(swapchainExtent_.width);
    viewport.height = static_cast<float>(swapchainExtent_.height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.offset = {0, 0};
    scissor.extent = swapchainExtent_;
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

    // Each camera renders into its Canvas rectangle (or the full viewport when
    // it is not bound to a Canvas). Cameras are ordered by Canvas z.
    for(uint32_t cameraIndex = 0; cameraIndex < cameras.size(); ++cameraIndex){
        const glm::vec4 normalized = cameras[cameraIndex].viewport;
        const int swapWidth = static_cast<int>(swapchainExtent_.width);
        const int swapHeight = static_cast<int>(swapchainExtent_.height);
        const int rectX = std::clamp(
            static_cast<int>(std::lround(normalized.x * swapWidth)), 0, swapWidth
        );
        const int rectY = std::clamp(
            static_cast<int>(std::lround(normalized.y * swapHeight)), 0, swapHeight
        );
        const int rectWidth = std::clamp(
            static_cast<int>(std::lround(normalized.z * swapWidth)), 0, swapWidth - rectX
        );
        const int rectHeight = std::clamp(
            static_cast<int>(std::lround(normalized.w * swapHeight)), 0, swapHeight - rectY
        );

        if(rectWidth <= 0 || rectHeight <= 0){
            continue;
        }

        VkViewport cameraViewport{};
        cameraViewport.x = static_cast<float>(rectX);
        cameraViewport.y = static_cast<float>(rectY);
        cameraViewport.width = static_cast<float>(rectWidth);
        cameraViewport.height = static_cast<float>(rectHeight);
        cameraViewport.minDepth = 0.0f;
        cameraViewport.maxDepth = 1.0f;
        vkCmdSetViewport(commandBuffer, 0, 1, &cameraViewport);

        VkRect2D cameraScissor{};
        cameraScissor.offset = {rectX, rectY};
        cameraScissor.extent = {
            static_cast<uint32_t>(rectWidth),
            static_cast<uint32_t>(rectHeight)
        };
        vkCmdSetScissor(commandBuffer, 0, 1, &cameraScissor);

        if(cameras[cameraIndex].hidden){
            // A hidden camera publishes a fully transparent image instead of
            // falling through to the default camera or rendering the scene.
            VkClearAttachment clearAttachments[2]{};
            clearAttachments[0].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            clearAttachments[0].clearValue.color.float32[0] = 0.0f;
            clearAttachments[0].clearValue.color.float32[1] = 0.0f;
            clearAttachments[0].clearValue.color.float32[2] = 0.0f;
            clearAttachments[0].clearValue.color.float32[3] = 0.0f;
            clearAttachments[1].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
            clearAttachments[1].clearValue.depthStencil.depth = 1.0f;
            clearAttachments[1].clearValue.depthStencil.stencil = 0;

            VkClearRect clearRect{};
            clearRect.rect.offset = {rectX, rectY};
            clearRect.rect.extent = {
                static_cast<uint32_t>(rectWidth),
                static_cast<uint32_t>(rectHeight)
            };
            clearRect.baseArrayLayer = 0;
            clearRect.layerCount = 1;
            vkCmdClearAttachments(
                commandBuffer,
                2,
                clearAttachments,
                1,
                &clearRect
            );
            continue;
        }

        if(cameraIndex > 0){
            VkClearAttachment clearAttachment{};
            clearAttachment.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
            clearAttachment.clearValue.depthStencil.depth = 1.0f;
            clearAttachment.clearValue.depthStencil.stencil = 0;

            VkClearRect clearRect{};
            clearRect.rect.offset = {rectX, rectY};
            clearRect.rect.extent = {
                static_cast<uint32_t>(rectWidth),
                static_cast<uint32_t>(rectHeight)
            };
            clearRect.baseArrayLayer = 0;
            clearRect.layerCount = 1;

            vkCmdClearAttachments(commandBuffer, 1, &clearAttachment, 1, &clearRect);
        }

        const CameraView& skyboxCamera = cameras[cameraIndex];
        drawSkyboxBackground(
            commandBuffer,
            skyboxCamera,
            findSkyboxResource(
                skyboxCamera.camera.skyboxMode,
                skyboxCamera.camera.skybox
            ),
            true
        );

        const uint32_t dynamicOffset = static_cast<uint32_t>(
            cameraUniformStride_ * cameras[cameraIndex].uniformIndex
        );
        vkCmdBindDescriptorSets(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            pipelineLayout_,
            0,
            1,
            &descriptorSets_[currentFrame_],
            1,
            &dynamicOffset
        );

        // Draw the DFS-ordered list. Each item may switch shader/skin pipeline
        // and, when skinned, binds its own set=1 descriptor set.
        for(const RenderItem& item : items){
            const size_t shaderIndex = item.shaderIndex;

            if(shaderIndex >= shaderPipelines_.size() ||
               item.gpuMesh == nullptr ||
               item.gpuMesh->subMeshes.empty()){
                continue;
            }

            const bool skinned =
                item.skinned &&
                item.skinSet != VK_NULL_HANDLE &&
                shaderIndex < skinnedShaderPipelines_.size() &&
                skinnedShaderPipelines_[shaderIndex] != VK_NULL_HANDLE;
            const VkPipeline pipeline = skinned
                ? skinnedShaderPipelines_[shaderIndex]
                : shaderPipelines_[shaderIndex];

            if(pipeline == VK_NULL_HANDLE){
                continue;
            }

            vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            const VkPipelineLayout drawLayout = skinned ? skinnedPipelineLayout_ : pipelineLayout_;

            if(skinned){
                vkCmdBindDescriptorSets(
                    commandBuffer,
                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                    skinnedPipelineLayout_,
                    1,
                    1,
                    &item.skinSet,
                    0,
                    nullptr
                );
                const VkBuffer vertexBuffers[] = {
                    item.gpuMesh->vertexBuffer,
                    item.gpuMesh->rangeBuffer
                };
                const VkDeviceSize offsets[] = {0, 0};
                vkCmdBindVertexBuffers(commandBuffer, 0, 2, vertexBuffers, offsets);
            }else{
                const VkBuffer vertexBuffers[] = {item.gpuMesh->vertexBuffer};
                const VkDeviceSize offsets[] = {0};
                vkCmdBindVertexBuffers(commandBuffer, 0, 1, vertexBuffers, offsets);
            }

            vkCmdBindIndexBuffer(commandBuffer, item.gpuMesh->indexBuffer, 0, VK_INDEX_TYPE_UINT32);

            for(const GpuSubMesh& subMesh : item.gpuMesh->subMeshes){
                if(subMesh.indexCount == 0 || subMesh.transparent){
                    continue;
                }

                PushConstants pushConstants{};
                pushConstants.model = item.model;
                pushConstants.color = subMesh.baseColor;
                pushConstants.material = glm::ivec4(
                    static_cast<int>(subMesh.albedoIndex),
                    static_cast<int>(subMesh.normalIndex),
                    static_cast<int>(subMesh.ormIndex),
                    0
                );
                pushConstants.materialParams = glm::vec4(
                    subMesh.metallic,
                    subMesh.roughness,
                    subMesh.normalScale,
                    subMesh.alphaCutoff
                );
                pushConstants.reflectionColor = glm::vec4(subMesh.reflectionColor, 1.0f);

                vkCmdPushConstants(
                    commandBuffer,
                    drawLayout,
                    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                    0,
                    sizeof(PushConstants),
                    &pushConstants
                );

                vkCmdDrawIndexed(
                    commandBuffer,
                    subMesh.indexCount,
                    1,
                    subMesh.firstIndex,
                    0,
                    0
                );
            }
        }

    // Depth-tested 3D particles. They are drawn after opaque geometry in the
    // same render pass, so the depth buffer occludes particles behind meshes.
    if(!particle3DBatches_.empty() &&
       particle3DPipeline_ != VK_NULL_HANDLE &&
       particleVertexBuffers_[currentFrame_].buffer != VK_NULL_HANDLE){
        const VkBuffer vertexBuffer =
            particleVertexBuffers_[currentFrame_].buffer;
        const VkDeviceSize vertexOffset = 0;
        vkCmdBindVertexBuffers(
            commandBuffer, 0, 1, &vertexBuffer, &vertexOffset
        );
        vkCmdBindPipeline(
            commandBuffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            particle3DPipeline_
        );
        bool additiveBound = false;
        for(const Particle3DBatch& batch : particle3DBatches_){
            if(batch.vertexCount == 0 || batch.textureSet == VK_NULL_HANDLE){
                continue;
            }
            const bool wantAdditive =
                batch.additive && particle3DAdditivePipeline_ != VK_NULL_HANDLE;
            if(wantAdditive != additiveBound){
                vkCmdBindPipeline(
                    commandBuffer,
                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                    wantAdditive
                        ? particle3DAdditivePipeline_
                        : particle3DPipeline_
                );
                additiveBound = wantAdditive;
            }
            const VkDescriptorSet sets[] = {
                descriptorSets_[currentFrame_],
                batch.textureSet
            };
            vkCmdBindDescriptorSets(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                particle3DPipelineLayout_,
                0,
                2,
                sets,
                1,
                &dynamicOffset
            );
            const glm::mat4& world = cameras[cameraIndex].worldMatrix;
            Particle3DPushConstants push{};
            push.cameraRight = glm::vec4(
                glm::normalize(glm::vec3(world[0])), 0.0f
            );
            push.cameraUp = glm::vec4(
                glm::normalize(glm::vec3(world[1])), 0.0f
            );
            vkCmdPushConstants(
                commandBuffer,
                particle3DPipelineLayout_,
                VK_SHADER_STAGE_VERTEX_BIT,
                0,
                sizeof(push),
                &push
            );
            vkCmdDraw(
                commandBuffer,
                batch.vertexCount,
                1,
                batch.firstVertex,
                0
            );
        }
    }
    }

    for(const CameraView& backgroundCamera : backgroundCameras){
        if(backgroundCamera.hidden){
            continue;
        }
        // The built-in ray-tracing shader samples the skybox and composes
        // clearColor itself, including alpha. Custom ray-tracing shaders keep
        // the engine-drawn background layer so they can write coverage alpha.
        if(backgroundCamera.rayTracingPipeline == rtPipeline_){
            continue;
        }
        const glm::vec4 normalized = backgroundCamera.viewport;
        const int swapWidth = static_cast<int>(swapchainExtent_.width);
        const int swapHeight = static_cast<int>(swapchainExtent_.height);
        const int rectX = std::clamp(
            static_cast<int>(std::lround(normalized.x * swapWidth)),
            0,
            swapWidth
        );
        const int rectY = std::clamp(
            static_cast<int>(std::lround(normalized.y * swapHeight)),
            0,
            swapHeight
        );
        const int rectWidth = std::clamp(
            static_cast<int>(std::lround(normalized.z * swapWidth)),
            0,
            swapWidth - rectX
        );
        const int rectHeight = std::clamp(
            static_cast<int>(std::lround(normalized.w * swapHeight)),
            0,
            swapHeight - rectY
        );
        if(rectWidth <= 0 || rectHeight <= 0){
            continue;
        }

        VkViewport backgroundViewport{};
        backgroundViewport.x = static_cast<float>(rectX);
        backgroundViewport.y = static_cast<float>(rectY);
        backgroundViewport.width = static_cast<float>(rectWidth);
        backgroundViewport.height = static_cast<float>(rectHeight);
        backgroundViewport.minDepth = 0.0f;
        backgroundViewport.maxDepth = 1.0f;
        vkCmdSetViewport(commandBuffer, 0, 1, &backgroundViewport);

        VkRect2D backgroundScissor{};
        backgroundScissor.offset = {rectX, rectY};
        backgroundScissor.extent = {
            static_cast<uint32_t>(rectWidth),
            static_cast<uint32_t>(rectHeight)
        };
        vkCmdSetScissor(commandBuffer, 0, 1, &backgroundScissor);

        drawSkyboxBackground(
            commandBuffer,
            backgroundCamera,
            findSkyboxResource(
                backgroundCamera.camera.skyboxMode,
                backgroundCamera.camera.skybox
            ),
            true
        );
    }

    vkCmdEndRenderPass(commandBuffer);

    const bool drawOit =
        !cameras.empty() && !cameras.back().hidden;
    if(drawOit){
        recordOitPass(
            commandBuffer,
            items,
            cameras.back().uniformIndex,
            cameras.back().viewport
        );
    }
    if(!cameras.empty()){
        recordOitComposite(
            commandBuffer,
            imageIndex,
            uiRects,
            drawOit,
            drawUi,
            !drawOit
        );
    }

    checkVk(vkEndCommandBuffer(commandBuffer), "vkEndCommandBuffer");
}

void Engine::Impl::collectRenderItems(
    BasicObject* object,
    const glm::mat4& parentMatrix,
    std::vector<RenderItem>& items,
    std::vector<CameraView>& cameras,
    std::vector<LightView>& lights
){
    if(object == nullptr){
        return;
    }

    CameraProp* cameraProp = dynamic_cast<CameraProp*>(object);
    if(object->hidden && cameraProp == nullptr){
        return;
    }

    const glm::mat4 worldMatrix = parentMatrix * toMatrix(object->transform);

    if(cameraProp != nullptr){
        CameraView cameraView{};
        cameraView.camera = cameraProp->camera;
        cameraView.worldMatrix = worldMatrix;
        cameraView.object = object;
        cameraView.hidden = object->hidden;
        cameraView.rayTracingPipeline = resolveRayTracingPipeline(
            cameraView.camera.raytracingShader
        );
        cameras.push_back(cameraView);

        if(GraphicPipeInputProp* pipeProp = dynamic_cast<GraphicPipeInputProp*>(object)){
            if(pipeProp->pipe != nullptr){
                pipeProp->pipe->bindInput(object);
            }
        }
    }

    // A hidden camera still emits a camera view (so its image-graph output
    // exists), but none of its children should be drawn or collected.
    if(object->hidden){
        return;
    }

    if(LightProp* lightProp = dynamic_cast<LightProp*>(object)){
        LightView lightView{};
        lightView.light = lightProp->light;
        lightView.worldMatrix = worldMatrix;
        lights.push_back(lightView);
    }

    if(MeshProp* meshProp = dynamic_cast<MeshProp*>(object)){
        ShaderProp* shaderProp = dynamic_cast<ShaderProp*>(object);

        if(shaderProp != nullptr){
            const size_t shaderIndex = resolveShaderIndex(*shaderProp);

            if(shaderIndex < shaderPipelines_.size()){
                RenderItem item{};
                item.object = object;
                item.model = worldMatrix;
                item.color = glm::vec3(
                    static_cast<float>(meshProp->mesh.color.x),
                    static_cast<float>(meshProp->mesh.color.y),
                    static_cast<float>(meshProp->mesh.color.z)
                );
                item.shaderIndex = shaderIndex;
                items.push_back(item);
            }
        }
    }

    for(BasicObject* child : object->const_children){
        collectRenderItems(child, worldMatrix, items, cameras, lights);
    }

    for(BasicObject* child : object->dynamic_children){
        collectRenderItems(child, worldMatrix, items, cameras, lights);
    }
}

void Engine::Impl::collectCanvases(
    BasicObject2D* object,
    std::vector<CanvasView>& canvases
){
    if(object == nullptr || object->hidden){
        return;
    }

    if(CanvasProp* canvasProp = dynamic_cast<CanvasProp*>(object)){
        Canvas& canvas = canvasProp->canvas;
        Transform2DProp* transform = dynamic_cast<Transform2DProp*>(object);

        if(transform != nullptr){
            if(canvas.pipe != nullptr){
                canvas.pipe->bindOutput(&canvas);
            }

            CanvasView view{};
            view.camera = canvas.pipe != nullptr
                ? canvas.pipe->input()
                : nullptr;
            view.canvasObject = object;
            view.rect = glm::vec4(
                static_cast<float>(transform->transform2D.position.x),
                static_cast<float>(transform->transform2D.position.y),
                static_cast<float>(transform->transform2D.width),
                static_cast<float>(transform->transform2D.height)
            );
            view.z = transform->transform2D.position.z;
            canvases.push_back(view);
        }
    }

    for(BasicObject2D* child : object->const_children){
        collectCanvases(child, canvases);
    }

    for(BasicObject2D* child : object->dynamic_children){
        collectCanvases(child, canvases);
    }
}

void Engine::Impl::collectUiRects(
    BasicObject2D* object,
    std::vector<UiRect>& uiRects
){
    if(object == nullptr || object->hidden){
        return;
    }

    Transform2DProp* transform = dynamic_cast<Transform2DProp*>(object);
    if(transform != nullptr){
        const Transform2D& transform2D = transform->transform2D;
        const glm::vec4 targetRect = glm::vec4(
            static_cast<float>(transform2D.position.x),
            static_cast<float>(transform2D.position.y),
            static_cast<float>(transform2D.width),
            static_cast<float>(transform2D.height)
        );
        const double z = transform2D.position.z;

        if(Rect2DProp* rectProp = dynamic_cast<Rect2DProp*>(object)){
            UiRect item{};
            item.rect = targetRect;
            item.color = glm::vec4(
                static_cast<float>(rectProp->color.x),
                static_cast<float>(rectProp->color.y),
                static_cast<float>(rectProp->color.z),
                static_cast<float>(rectProp->color.w)
            );
            item.uv = glm::vec4(0.0f, 1.0f, 1.0f, 0.0f);
            item.textureSet = uiWhiteTextureSet_;
            item.z = z;
            uiRects.push_back(item);
        }

        if(TextProp* textProp = dynamic_cast<TextProp*>(object)){
            if(!textProp->text.empty() && textProp->fontSize > 0.0f){
                // 2D font sizes are typographic points (1pt = 96/72 logical
                // pixels). They stay constant when the window, the editor
                // preview, or the content viewport is scaled.
                constexpr float kPixelsPerPoint = 96.0f / 72.0f;
                const float viewportWidthPx = std::max(
                    1.0f,
                    static_cast<float>(swapchainExtent_.width) *
                        contentViewport_.z
                );
                const float viewportHeightPx = std::max(
                    1.0f,
                    static_cast<float>(swapchainExtent_.height) *
                        contentViewport_.w
                );
                const float boxWidthPx = std::max(
                    1.0f,
                    targetRect.z * viewportWidthPx
                );
                const float boxHeightPx = std::max(
                    1.0f,
                    targetRect.w * viewportHeightPx
                );

                engineg::text::TextStyle style;
                style.text = textProp->text;
                style.font = textProp->font;
                style.fontSize = textProp->fontSize;
                // 2D text wraps to the Transform2D width. A positive
                // maxWidth (also in points) can only narrow the wrap width.
                float wrapWidthPt = boxWidthPx / kPixelsPerPoint;
                if(textProp->maxWidth > 0.0){
                    wrapWidthPt = std::min(
                        wrapWidthPt,
                        static_cast<float>(textProp->maxWidth)
                    );
                }
                style.maxWidth = wrapWidthPt;
                style.lineSpacing = textProp->lineSpacing;
                const float pixelsPerUnit = kPixelsPerPoint;
                float blockWidth = 0.0f;
                float blockHeight = 0.0f;
                const VkDescriptorSet textureSet = ensureTextTexture(
                    style, pixelsPerUnit, blockWidth, blockHeight
                );
                if(textureSet != VK_NULL_HANDLE &&
                   blockWidth > 0.0f && blockHeight > 0.0f){
                    const engineg::text::HAlign hAlign =
                        textProp->hAlign == TextProp::HAlign::Center
                        ? engineg::text::HAlign::Center
                        : (textProp->hAlign == TextProp::HAlign::Right
                            ? engineg::text::HAlign::Right
                            : engineg::text::HAlign::Left);
                    const engineg::text::VAlign vAlign =
                        textProp->vAlign == TextProp::VAlign::Middle
                        ? engineg::text::VAlign::Middle
                        : (textProp->vAlign == TextProp::VAlign::Bottom
                            ? engineg::text::VAlign::Bottom
                            : engineg::text::VAlign::Top);
                    const float blockWidthPx = blockWidth * kPixelsPerPoint;
                    const float blockHeightPx = blockHeight * kPixelsPerPoint;
                    const float offsetX =
                        engineg::text::TextRenderer::anchorOffsetX(
                            hAlign, blockWidthPx, boxWidthPx
                        );
                    const float offsetY =
                        engineg::text::TextRenderer::anchorOffsetY(
                            vAlign, blockHeightPx, boxHeightPx
                        );
                    UiRect item{};
                    item.rect = glm::vec4(
                        targetRect.x + offsetX / viewportWidthPx,
                        targetRect.y + offsetY / viewportHeightPx,
                        blockWidthPx / viewportWidthPx,
                        blockHeightPx / viewportHeightPx
                    );
                    item.color = glm::vec4(
                        static_cast<float>(textProp->color.x),
                        static_cast<float>(textProp->color.y),
                        static_cast<float>(textProp->color.z),
                        static_cast<float>(textProp->color.w)
                    );
                    item.uv = glm::vec4(0.0f, 1.0f, 1.0f, 0.0f);
                    item.textureSet = textureSet;
                    item.z = z;
                    uiRects.push_back(item);
                }
            }
        }

        if(SpriteProp* sprite = dynamic_cast<SpriteProp*>(object)){
            const uint32_t textureIndex = loadUiImageTexture(sprite->source);
            if(textureIndex != 0){
                UiRect item{};
                item.rect = targetRect;
                item.color = glm::vec4(
                    static_cast<float>(sprite->color.x),
                    static_cast<float>(sprite->color.y),
                    static_cast<float>(sprite->color.z),
                    static_cast<float>(sprite->color.w)
                );
                float u0 = static_cast<float>(sprite->uv.x);
                float v0 = static_cast<float>(sprite->uv.y);
                float u1 = static_cast<float>(sprite->uv.z);
                float v1 = static_cast<float>(sprite->uv.w);
                if(sprite->flipX){
                    std::swap(u0, u1);
                }
                // Source textures are stored bottom-up, so a top-left UV
                // origin maps to v = 1 at the top of the rectangle.
                float top = 1.0f - v0;
                float bottom = 1.0f - v1;
                if(sprite->flipY){
                    std::swap(top, bottom);
                }
                item.uv = glm::vec4(u0, top, u1, bottom);
                item.textureSet = uiTextureDescriptorForAlbedo(
                    textureIndex,
                    sprite->filter == SpriteProp::Filter::Nearest
                );
                item.z = z;
                uiRects.push_back(item);
            }
        }

        if(SvgProp* svg = dynamic_cast<SvgProp*>(object)){
            const uint32_t textureIndex = loadUiImageTexture(svg->source);
            if(textureIndex != 0){
                UiRect item{};
                item.rect = targetRect;
                item.color = glm::vec4(
                    static_cast<float>(svg->color.x),
                    static_cast<float>(svg->color.y),
                    static_cast<float>(svg->color.z),
                    static_cast<float>(svg->color.w)
                );
                item.uv = glm::vec4(0.0f, 1.0f, 1.0f, 0.0f);
                item.textureSet = uiTextureDescriptorForAlbedo(textureIndex, false);
                item.z = z;
                uiRects.push_back(item);
            }
        }

        if(VideoProp* video = dynamic_cast<VideoProp*>(object)){
            const VkDescriptorSet videoSet = updateVideoTexture(video);
            const int frameWidth = video->frameWidth();
            const int frameHeight = video->frameHeight();
            if(videoSet != VK_NULL_HANDLE && frameWidth > 0 && frameHeight > 0){
                UiRect item{};
                item.rect = targetRect;
                item.color = glm::vec4(
                    1.0f, 1.0f, 1.0f,
                    static_cast<float>(video->opacity)
                );
                item.uv = glm::vec4(0.0f, 1.0f, 1.0f, 0.0f);
                item.textureSet = videoSet;
                item.z = z;

                const float sourceAspect =
                    static_cast<float>(frameWidth) / static_cast<float>(frameHeight);
                const float targetAspect =
                    targetRect.z > 0.0f && targetRect.w > 0.0f
                        ? targetRect.z / targetRect.w
                        : sourceAspect;
                if(video->fit == VideoProp::Fit::Contain){
                    float drawWidth = targetRect.z;
                    float drawHeight = targetRect.w;
                    if(targetAspect > sourceAspect){
                        drawWidth = targetRect.w * sourceAspect;
                    }else if(targetAspect < sourceAspect){
                        drawHeight = targetRect.z / sourceAspect;
                    }
                    item.rect = glm::vec4(
                        targetRect.x + (targetRect.z - drawWidth) * 0.5f,
                        targetRect.y + (targetRect.w - drawHeight) * 0.5f,
                        drawWidth,
                        drawHeight
                    );
                }else if(video->fit == VideoProp::Fit::Cover){
                    const float cropX = targetAspect > sourceAspect
                        ? sourceAspect / targetAspect
                        : 1.0f;
                    const float cropY = sourceAspect > targetAspect
                        ? targetAspect / sourceAspect
                        : 1.0f;
                    const float u0 = (1.0f - cropX) * 0.5f;
                    const float u1 = 1.0f - u0;
                    const float v0 = (1.0f - cropY) * 0.5f;
                    const float v1 = 1.0f - v0;
                    item.uv = glm::vec4(u0, 1.0f - v0, u1, 1.0f - v1);
                }
                uiRects.push_back(item);
            }
        }

        if(ParticleSystem2DProp* particles =
               dynamic_cast<ParticleSystem2DProp*>(object)){
            uint32_t textureIndex = 0;
            if(!particles->texture.empty()){
                textureIndex = loadUiImageTexture(particles->texture);
            }
            const VkDescriptorSet textureSet = textureIndex != 0
                ? uiTextureDescriptorForAlbedo(textureIndex, false)
                : uiWhiteTextureSet_;
            for(const Particle2D& particle : particles->particles()){
                Vec2 position = particle.position;
                if(!particles->simulateInWorldSpace){
                    position.x += transform2D.position.x;
                    position.y += transform2D.position.y;
                }
                const float size = static_cast<float>(particle.size);
                UiRect item{};
                item.rect = glm::vec4(
                    static_cast<float>(position.x) - size * 0.5f,
                    static_cast<float>(position.y) - size * 0.5f,
                    size,
                    size
                );
                item.color = glm::vec4(
                    static_cast<float>(particle.color.x),
                    static_cast<float>(particle.color.y),
                    static_cast<float>(particle.color.z),
                    static_cast<float>(particle.color.w)
                );
                item.uv = glm::vec4(0.0f, 1.0f, 1.0f, 0.0f);
                item.textureSet = textureSet;
                item.additive =
                    particles->blendMode == ParticleSystem2DProp::BlendMode::Additive;
                item.z = z;
                uiRects.push_back(item);
            }
        }
    }

    for(BasicObject2D* child : object->const_children){
        collectUiRects(child, uiRects);
    }

    for(BasicObject2D* child : object->dynamic_children){
        collectUiRects(child, uiRects);
    }
}

void Engine::Impl::collectParticle3DQuads(
    BasicObject* object,
    const glm::mat4& parentMatrix,
    const std::vector<CameraView>& cameras,
    std::vector<UiRect>& uiRects
){
    if(object == nullptr || object->hidden){
        return;
    }

    const glm::mat4 worldMatrix = parentMatrix * toMatrix(object->transform);
    if(ParticleSystemProp* particles =
           dynamic_cast<ParticleSystemProp*>(object)){
        if(!particles->particles().empty() && !cameras.empty()){
            VkDescriptorSet textureSet = uiWhiteTextureSet_;
            if(!particles->texture.empty()){
                const uint32_t textureIndex =
                    loadUiImageTexture(particles->texture);
                if(textureIndex != 0){
                    textureSet = uiTextureDescriptorForAlbedo(textureIndex, false);
                }
            }
            const bool additive =
                particles->blendMode == ParticleSystemProp::BlendMode::Additive;
            for(const CameraView& camera : cameras){
                if(camera.hidden){
                    continue;
                }
                const glm::mat4& viewProjection = camera.viewProjection;
                const glm::vec4 viewport = camera.viewport;
                const glm::vec3 right = glm::normalize(
                    glm::vec3(camera.worldMatrix[0])
                );
                for(const Particle3D& particle : particles->particles()){
                    const glm::vec4 local(
                        static_cast<float>(particle.position.x),
                        static_cast<float>(particle.position.y),
                        static_cast<float>(particle.position.z),
                        1.0f
                    );
                    const glm::vec4 world = particles->simulateInWorldSpace
                        ? local
                        : worldMatrix * local;
                    const glm::vec4 clip = viewProjection * world;
                    if(clip.w <= 1.0e-5f){
                        continue;
                    }
                    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
                    if(ndc.z < 0.0f || ndc.z > 1.0f){
                        continue;
                    }
                    const float size = static_cast<float>(particle.size);
                    const glm::vec4 clipEdge = viewProjection *
                        (world + glm::vec4(right * size, 0.0f));
                    if(clipEdge.w <= 1.0e-5f){
                        continue;
                    }
                    const glm::vec3 edgeNdc = glm::vec3(clipEdge) / clipEdge.w;
                    const float width =
                        std::fabs(edgeNdc.x - ndc.x) * 0.5f * viewport.z;
                    if(!(width > 0.0f)){
                        continue;
                    }
                    const float centerX =
                        viewport.x + (ndc.x * 0.5f + 0.5f) * viewport.z;
                    const float centerY =
                        viewport.y + (ndc.y * 0.5f + 0.5f) * viewport.w;
                    UiRect item{};
                    item.rect = glm::vec4(
                        centerX - width * 0.5f,
                        centerY - width * 0.5f,
                        width,
                        width
                    );
                    item.color = glm::vec4(
                        static_cast<float>(particle.color.x),
                        static_cast<float>(particle.color.y),
                        static_cast<float>(particle.color.z),
                        static_cast<float>(particle.color.w)
                    );
                    item.uv = glm::vec4(0.0f, 1.0f, 1.0f, 0.0f);
                    item.textureSet = textureSet;
                    item.additive = additive;
                    // Draw 3D particles above the scene and beneath authored
                    // 2D content. Depth orders particles within the overlay.
                    item.z = -1.0e9 + static_cast<double>(ndc.z);
                    uiRects.push_back(item);
                }
            }
        }
    }

    for(BasicObject* child : object->const_children){
        collectParticle3DQuads(child, worldMatrix, cameras, uiRects);
    }
    for(BasicObject* child : object->dynamic_children){
        collectParticle3DQuads(child, worldMatrix, cameras, uiRects);
    }
}

const Engine::Impl::GpuMesh& Engine::Impl::ensureMesh(BasicObject* object){
    const auto found = meshes_.find(object);
    if(found != meshes_.end()){
        return found->second;
    }

    GpuMesh gpuMesh{};
    MeshProp* meshProp = dynamic_cast<MeshProp*>(object);

    if(meshProp == nullptr || meshProp->mesh.vertices.empty() || meshProp->mesh.faces.empty()){
        return meshes_.emplace(object, gpuMesh).first->second;
    }

    const Mesh& mesh = meshProp->mesh;

    if(mesh.normals.has_value() && mesh.normals->size() != mesh.vertices.size()){
        throw std::runtime_error("Mesh normal count does not match its vertex count");
    }

    if(mesh.texCoords.has_value() && mesh.texCoords->size() != mesh.vertices.size()){
        throw std::runtime_error("Mesh UV count does not match its vertex count");
    }

    const bool hasSkin = mesh.skeleton.has_value();

    if(hasSkin && (mesh.influenceOffsets.size() != mesh.vertices.size() + 1 || mesh.influences.empty())){
        throw std::runtime_error("Mesh has a skeleton but its vertex influence table is incomplete");
    }

    if(hasSkin && mesh.influenceOffsets.back() != mesh.influences.size()){
        throw std::runtime_error("Mesh influence offsets do not cover its influence array");
    }

    struct FaceRange {
        size_t firstFace = 0;
        size_t faceCount = 0;
        size_t materialIndex = 0;
    };

    std::vector<FaceRange> ranges;

    if(mesh.subMeshes.empty()){
        ranges.push_back({0, mesh.faces.size(), 0});
    }else{
        size_t nextFace = 0;

        for(const SubMesh& subMesh : mesh.subMeshes){
            if(subMesh.faceCount == 0 ||
               subMesh.firstFace != nextFace ||
               subMesh.firstFace + subMesh.faceCount > mesh.faces.size()){
                throw std::runtime_error("Mesh submesh ranges must be contiguous and within the face array");
            }

            if(!mesh.materials.empty() && subMesh.materialIndex >= mesh.materials.size()){
                throw std::runtime_error("Mesh submesh references a material that does not exist");
            }

            ranges.push_back({subMesh.firstFace, subMesh.faceCount, subMesh.materialIndex});
            nextFace += subMesh.faceCount;
        }

        if(nextFace != mesh.faces.size()){
            throw std::runtime_error("Mesh submesh ranges do not cover all faces");
        }
    }

    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<GpuInfluenceRange> gpuRanges;
    vertices.reserve(mesh.faces.size() * 3);
    indices.reserve(mesh.faces.size() * 3);

    if(hasSkin){
        gpuRanges.reserve(mesh.faces.size() * 3);
    }

    const bool hasNormals = mesh.normals.has_value();
    const bool hasTexCoords = mesh.texCoords.has_value();

    for(const FaceRange& range : ranges){
        GpuSubMesh gpuSubMesh{};
        gpuSubMesh.firstIndex = static_cast<uint32_t>(indices.size());
        glm::vec3 centerSum(0.0f);
        size_t centerSamples = 0;

        if(!mesh.materials.empty() && range.materialIndex < mesh.materials.size()){
            const MeshMaterial& material = mesh.materials[range.materialIndex];

            gpuSubMesh.baseColor = glm::vec4(
                static_cast<float>(material.baseColor.x),
                static_cast<float>(material.baseColor.y),
                static_cast<float>(material.baseColor.z),
                static_cast<float>(material.baseColor.w)
            );
            gpuSubMesh.reflectionColor = glm::vec3(
                static_cast<float>(material.reflectionColor.x),
                static_cast<float>(material.reflectionColor.y),
                static_cast<float>(material.reflectionColor.z)
            );
            gpuSubMesh.transparent = material.alphaMode == AlphaMode::Blend;
            gpuSubMesh.metallic = material.metallic;
            gpuSubMesh.roughness = material.roughness;
            gpuSubMesh.normalScale = material.normalScale;
            gpuSubMesh.ior = material.ior;
            gpuSubMesh.alphaCutoff = material.alphaMode == AlphaMode::Blend
                ? 0.0f
                : material.alphaCutoff;

            gpuSubMesh.albedoIndex = resolveTextureIndex(
                mesh,
                material.albedoTexture,
                material.albedoPath,
                TextureRole::Albedo
            );
            gpuSubMesh.normalIndex = resolveTextureIndex(
                mesh,
                material.normalTexture,
                material.normalPath,
                TextureRole::Normal
            );
            gpuSubMesh.ormIndex = resolveTextureIndex(
                mesh,
                material.ormTexture,
                material.ormPath,
                TextureRole::Orm
            );
        }else{
            gpuSubMesh.baseColor = glm::vec4(
                static_cast<float>(mesh.color.x),
                static_cast<float>(mesh.color.y),
                static_cast<float>(mesh.color.z),
                1.0f
            );
        }

        for(size_t faceIndex = range.firstFace; faceIndex < range.firstFace + range.faceCount; ++faceIndex){
            const Face& face = mesh.faces[faceIndex];

            if(face.v1 >= mesh.vertices.size() || face.v2 >= mesh.vertices.size() || face.v3 >= mesh.vertices.size()){
                throw std::runtime_error("Mesh face references a vertex that does not exist");
            }

            const Vec3& v1 = mesh.vertices[face.v1];
            const Vec3& v2 = mesh.vertices[face.v2];
            const Vec3& v3 = mesh.vertices[face.v3];

            const double edge1X = v2.x - v1.x;
            const double edge1Y = v2.y - v1.y;
            const double edge1Z = v2.z - v1.z;
            const double edge2X = v3.x - v1.x;
            const double edge2Y = v3.y - v1.y;
            const double edge2Z = v3.z - v1.z;

            double normalX = edge1Y * edge2Z - edge1Z * edge2Y;
            double normalY = edge1Z * edge2X - edge1X * edge2Z;
            double normalZ = edge1X * edge2Y - edge1Y * edge2X;
            const double normalLength = std::sqrt(normalX * normalX + normalY * normalY + normalZ * normalZ);

            if(normalLength > 1.0e-12){
                normalX /= normalLength;
                normalY /= normalLength;
                normalZ /= normalLength;
            }else{
                normalX = 0.0;
                normalY = 1.0;
                normalZ = 0.0;
            }

            const glm::vec3 faceNormal(
                static_cast<float>(normalX),
                static_cast<float>(normalY),
                static_cast<float>(normalZ)
            );

            const Vec3* triangleVertices[] = {&v1, &v2, &v3};
            const size_t vertexIndices[] = {face.v1, face.v2, face.v3};

            for(size_t corner = 0; corner < 3; ++corner){
                const Vec3& sourceVertex = *triangleVertices[corner];

                Vertex gpuVertex{};
                gpuVertex.position = glm::vec3(
                    static_cast<float>(sourceVertex.x),
                    static_cast<float>(sourceVertex.y),
                    static_cast<float>(sourceVertex.z)
                );
                centerSum += gpuVertex.position;
                ++centerSamples;

                if(hasNormals){
                    const Vec3& sourceNormal = (*mesh.normals)[vertexIndices[corner]];
                    const glm::vec3 normal(
                        static_cast<float>(sourceNormal.x),
                        static_cast<float>(sourceNormal.y),
                        static_cast<float>(sourceNormal.z)
                    );

                    gpuVertex.normal = glm::dot(normal, normal) > 1.0e-12f
                        ? glm::normalize(normal)
                        : faceNormal;
                }else{
                    gpuVertex.normal = faceNormal;
                }

                if(hasTexCoords){
                    const Vec2& sourceUv = (*mesh.texCoords)[vertexIndices[corner]];
                    gpuVertex.uv = glm::vec2(
                        static_cast<float>(sourceUv.x),
                        static_cast<float>(sourceUv.y)
                    );
                }else{
                    gpuVertex.uv = glm::vec2(0.0f);
                }

                indices.push_back(static_cast<uint32_t>(vertices.size()));
                vertices.push_back(gpuVertex);

                if(hasSkin){
                    const size_t sourceIndex = vertexIndices[corner];
                    const uint32_t first = mesh.influenceOffsets[sourceIndex];
                    const uint32_t end = mesh.influenceOffsets[sourceIndex + 1];

                    if(end < first || end > mesh.influences.size() || end == first){
                        throw std::runtime_error("Mesh contains a vertex without valid skin influences");
                    }

                    gpuRanges.push_back({first, end - first});
                }
            }
        }

        gpuSubMesh.indexCount = static_cast<uint32_t>(indices.size()) - gpuSubMesh.firstIndex;

        if(centerSamples > 0){
            gpuSubMesh.center = centerSum / static_cast<float>(centerSamples);
        }

        gpuMesh.subMeshes.push_back(gpuSubMesh);
    }

    const VkDeviceSize vertexBufferSize = static_cast<VkDeviceSize>(sizeof(Vertex) * vertices.size());
    const VkDeviceSize indexBufferSize = static_cast<VkDeviceSize>(sizeof(uint32_t) * indices.size());

    VkBuffer vertexStagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory vertexStagingMemory = VK_NULL_HANDLE;
    createBuffer(
        vertexBufferSize,
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        vertexStagingBuffer,
        vertexStagingMemory
    );

    void* vertexData = nullptr;
    checkVk(vkMapMemory(device_, vertexStagingMemory, 0, vertexBufferSize, 0, &vertexData), "vkMapMemory");
    std::memcpy(vertexData, vertices.data(), static_cast<size_t>(vertexBufferSize));
    vkUnmapMemory(device_, vertexStagingMemory);

    VkBuffer indexStagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory indexStagingMemory = VK_NULL_HANDLE;
    createBuffer(
        indexBufferSize,
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        indexStagingBuffer,
        indexStagingMemory
    );

    void* indexData = nullptr;
    checkVk(vkMapMemory(device_, indexStagingMemory, 0, indexBufferSize, 0, &indexData), "vkMapMemory");
    std::memcpy(indexData, indices.data(), static_cast<size_t>(indexBufferSize));
    vkUnmapMemory(device_, indexStagingMemory);

    createBuffer(
        vertexBufferSize,
        VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
        gpuMesh.vertexBuffer,
        gpuMesh.vertexMemory
    );

    createBuffer(
        indexBufferSize,
        VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
        gpuMesh.indexBuffer,
        gpuMesh.indexMemory
    );

    copyBuffer(vertexStagingBuffer, gpuMesh.vertexBuffer, vertexBufferSize);
    copyBuffer(indexStagingBuffer, gpuMesh.indexBuffer, indexBufferSize);

    vkDestroyBuffer(device_, vertexStagingBuffer, nullptr);
    vkFreeMemory(device_, vertexStagingMemory, nullptr);
    vkDestroyBuffer(device_, indexStagingBuffer, nullptr);
    vkFreeMemory(device_, indexStagingMemory, nullptr);

    if(hasSkin){
        const Skeleton& skeleton = *mesh.skeleton;

        if(skeleton.bones.empty() || gpuRanges.size() != vertices.size()){
            throw std::runtime_error("Mesh skeleton data is not valid for skinning");
        }

        for(const VertexInfluence& influence : mesh.influences){
            if(influence.bone >= skeleton.bones.size()){
                throw std::runtime_error("Mesh influence references a bone that does not exist");
            }
        }

        const VkDeviceSize rangeBufferSize =
            static_cast<VkDeviceSize>(sizeof(GpuInfluenceRange)) * gpuRanges.size();
        VkBuffer rangeStagingBuffer = VK_NULL_HANDLE;
        VkDeviceMemory rangeStagingMemory = VK_NULL_HANDLE;
        createBuffer(
            rangeBufferSize,
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            rangeStagingBuffer,
            rangeStagingMemory
        );

        void* rangeData = nullptr;
        checkVk(
            vkMapMemory(device_, rangeStagingMemory, 0, rangeBufferSize, 0, &rangeData),
            "vkMapMemory(skin ranges)"
        );
        std::memcpy(rangeData, gpuRanges.data(), static_cast<size_t>(rangeBufferSize));
        vkUnmapMemory(device_, rangeStagingMemory);

        std::vector<GpuInfluence> gpuInfluences;
        gpuInfluences.reserve(mesh.influences.size());

        for(const VertexInfluence& influence : mesh.influences){
            gpuInfluences.push_back({influence.bone, influence.weight});
        }

        const VkDeviceSize influenceBufferSize =
            static_cast<VkDeviceSize>(sizeof(GpuInfluence)) * gpuInfluences.size();
        VkBuffer influenceStagingBuffer = VK_NULL_HANDLE;
        VkDeviceMemory influenceStagingMemory = VK_NULL_HANDLE;
        createBuffer(
            influenceBufferSize,
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            influenceStagingBuffer,
            influenceStagingMemory
        );

        void* influenceData = nullptr;
        checkVk(
            vkMapMemory(device_, influenceStagingMemory, 0, influenceBufferSize, 0, &influenceData),
            "vkMapMemory(skin influences)"
        );
        std::memcpy(influenceData, gpuInfluences.data(), static_cast<size_t>(influenceBufferSize));
        vkUnmapMemory(device_, influenceStagingMemory);

        createBuffer(
            rangeBufferSize,
            VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            gpuMesh.rangeBuffer,
            gpuMesh.rangeMemory
        );
        createBuffer(
            influenceBufferSize,
            VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            gpuMesh.influenceBuffer,
            gpuMesh.influenceMemory
        );

        copyBuffer(rangeStagingBuffer, gpuMesh.rangeBuffer, rangeBufferSize);
        copyBuffer(influenceStagingBuffer, gpuMesh.influenceBuffer, influenceBufferSize);

        vkDestroyBuffer(device_, rangeStagingBuffer, nullptr);
        vkFreeMemory(device_, rangeStagingMemory, nullptr);
        vkDestroyBuffer(device_, influenceStagingBuffer, nullptr);
        vkFreeMemory(device_, influenceStagingMemory, nullptr);

        gpuMesh.skinned = true;
        gpuMesh.influenceCount = static_cast<uint32_t>(gpuInfluences.size());
        gpuMesh.restPalette = AnimationRuntime::restPalette(skeleton);
    }

    return meshes_.emplace(object, gpuMesh).first->second;
}

uint32_t Engine::Impl::findMemoryType(uint32_t typeFilter, VkMemoryPropertyFlags properties) const{
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memoryProperties);

    for(uint32_t index = 0; index < memoryProperties.memoryTypeCount; ++index){
        const bool matchesType = (typeFilter & (1u << index)) != 0;
        const bool matchesProperties =
            (memoryProperties.memoryTypes[index].propertyFlags & properties) == properties;

        if(matchesType && matchesProperties){
            return index;
        }
    }

    throw std::runtime_error("No Vulkan memory type matches the requested properties");
}

void Engine::Impl::createBuffer(
    VkDeviceSize size,
    VkBufferUsageFlags usage,
    VkMemoryPropertyFlags properties,
    VkBuffer& buffer,
    VkDeviceMemory& memory
) const{
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = size;
    bufferInfo.usage = usage;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    checkVk(vkCreateBuffer(device_, &bufferInfo, nullptr, &buffer), "vkCreateBuffer");

    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device_, buffer, &requirements);

    VkMemoryAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = findMemoryType(requirements.memoryTypeBits, properties);

    VkMemoryAllocateFlagsInfo allocateFlagsInfo{};
    if((usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) != 0){
        allocateFlagsInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO;
        allocateFlagsInfo.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
        allocateInfo.pNext = &allocateFlagsInfo;
    }

    checkVk(vkAllocateMemory(device_, &allocateInfo, nullptr, &memory), "vkAllocateMemory");
    checkVk(vkBindBufferMemory(device_, buffer, memory, 0), "vkBindBufferMemory");
}

void Engine::Impl::copyBuffer(VkBuffer source, VkBuffer destination, VkDeviceSize size) const{
    VkCommandBufferAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocateInfo.commandPool = commandPool_;
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandBufferCount = 1;

    VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
    checkVk(vkAllocateCommandBuffers(device_, &allocateInfo, &commandBuffer), "vkAllocateCommandBuffers");

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    checkVk(vkBeginCommandBuffer(commandBuffer, &beginInfo), "vkBeginCommandBuffer");

    VkBufferCopy copyRegion{};
    copyRegion.size = size;
    vkCmdCopyBuffer(commandBuffer, source, destination, 1, &copyRegion);

    checkVk(vkEndCommandBuffer(commandBuffer), "vkEndCommandBuffer");

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer;

    checkVk(vkQueueSubmit(graphicsQueue_, 1, &submitInfo, VK_NULL_HANDLE), "vkQueueSubmit");
    checkVk(vkQueueWaitIdle(graphicsQueue_), "vkQueueWaitIdle");

    vkFreeCommandBuffers(device_, commandPool_, 1, &commandBuffer);
}
