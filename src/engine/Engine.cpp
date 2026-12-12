#define GLM_FORCE_DEPTH_ZERO_TO_ONE

#include "Engine.hpp"

#include "objects/BasicObject.hpp"
#include "objects/properties/Camera.hpp"
#include "objects/properties/Light.hpp"
#include "objects/properties/Mesh.hpp"
#include "objects/properties/Shader.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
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

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

namespace {

constexpr uint32_t kFramesInFlight = 2;
constexpr uint32_t kMaxLights = 8;
constexpr uint32_t kMaxTextures = 16;
constexpr const char* kValidationLayerName = "VK_LAYER_KHRONOS_validation";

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

struct CameraUniform {
    glm::mat4 viewProjection;
    glm::vec4 cameraPosition;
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

static_assert(sizeof(CameraUniform) == 80, "Camera uniform layout must match the shader");
static_assert(sizeof(PushConstants) <= 128, "Push constant block exceeds the guaranteed size");
static_assert(sizeof(GpuLight) == 48, "Light layout must match the shader");
static_assert(sizeof(LightUniform) == 16 + 48 * kMaxLights, "Light uniform layout must match the shader");

struct QueueFamilyIndices {
    uint32_t graphics = std::numeric_limits<uint32_t>::max();
    uint32_t present = std::numeric_limits<uint32_t>::max();

    bool complete() const{
        return graphics != std::numeric_limits<uint32_t>::max() && present != std::numeric_limits<uint32_t>::max();
    }
};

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
    std::filesystem::path vertexPath;
    std::filesystem::path fragmentPath;

    static ShaderConfig fromJson(const std::string& text){
        const std::unordered_map<std::string, std::string> values = ShaderJsonReader(text).parse();

        const auto vertex = values.find("vertex");
        const auto fragment = values.find("fragment");

        if(vertex == values.end() || vertex->second.empty()){
            throw std::runtime_error("Shader config JSON is missing 'vertex'");
        }

        if(fragment == values.end() || fragment->second.empty()){
            throw std::runtime_error("Shader config JSON is missing 'fragment'");
        }

        ShaderConfig config{};
        config.vertexFile = vertex->second;
        config.fragmentFile = fragment->second;

        return config;
    }

    std::string toJson() const{
        return std::string("{\n")
            + "    \"vertex\": \"" + escapeJsonString(vertexFile) + "\",\n"
            + "    \"fragment\": \"" + escapeJsonString(fragmentFile) + "\"\n"
            + "}";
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

class Engine::Impl {
    public:
        Impl(BasicObject* root, int width, int height, const std::string& title);
        ~Impl();

        void update();
        void render();
        bool shouldClose() const;

        BasicObject* rootObject() const{
            return rootObject_;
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
        };

        struct GpuTexture {
            VkImage image = VK_NULL_HANDLE;
            VkDeviceMemory memory = VK_NULL_HANDLE;
            VkImageView view = VK_NULL_HANDLE;
        };

        struct RenderItem {
            BasicObject* object = nullptr;
            glm::mat4 model = glm::mat4(1.0f);
            glm::vec3 color = glm::vec3(1.0f);
            const GpuMesh* gpuMesh = nullptr;
            size_t shaderIndex = kInvalidShaderIndex;
        };

        struct CameraView {
            Camera camera;
            glm::mat4 worldMatrix = glm::mat4(1.0f);
        };

        struct LightView {
            Light light;
            glm::mat4 worldMatrix = glm::mat4(1.0f);
        };

        void initWindow(int width, int height, const std::string& title);
        void initVulkan();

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

        void createCommandPool();
        void createTextureSampler();
        void loadTextures(BasicObject* object);
        void loadTexturesRecursive(BasicObject* object);
        uint32_t loadTexture(const std::string& path, TextureRole role);
        uint32_t uploadTexturePixels(
            const uint8_t* pixels,
            int width,
            int height,
            const std::string& key,
            TextureRole role
        );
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
        void destroyTextures();
        void createOitResources();
        void destroyOitResources();
        void createOitRenderPasses();
        void createOitPipelines();
        void createOitCompositeDescriptors();
        void recordOitPass(
            VkCommandBuffer commandBuffer,
            const std::vector<RenderItem>& items,
            uint32_t cameraIndex
        );
        void recordOitComposite(VkCommandBuffer commandBuffer, uint32_t imageIndex);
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

        void recreateSwapchain();
        void cleanupSwapchain();
        void cleanup();

        void updateCameraUniforms(uint32_t frameIndex, const std::vector<CameraUniform>& uniforms);
        void updateLightUniform(uint32_t frameIndex, const std::vector<GpuLight>& lights);
        void recordCommandBuffer(
            VkCommandBuffer commandBuffer,
            uint32_t imageIndex,
            const std::vector<RenderItem>& items,
            const std::vector<CameraView>& cameras
        );
        void collectRenderItems(
            BasicObject* object,
            const glm::mat4& parentMatrix,
            std::vector<RenderItem>& items,
            std::vector<CameraView>& cameras,
            std::vector<LightView>& lights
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
        BasicObject* rootObject_ = nullptr;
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
        VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
        std::vector<VkPipeline> shaderPipelines_;
        std::vector<VkPipeline> transparentShaderPipelines_;
        std::vector<VkPipeline> transparentBackShaderPipelines_;

        std::vector<ShaderConfig> shaders_;
        std::unordered_map<std::string, size_t> shaderIndexByFile_;
        std::unordered_set<std::string> warnedShaderFiles_;

        VkCommandPool commandPool_ = VK_NULL_HANDLE;
        std::vector<VkCommandBuffer> commandBuffers_;

        std::vector<VkBuffer> cameraUniformBuffers_;
        std::vector<VkDeviceMemory> cameraUniformMemories_;
        std::vector<void*> cameraUniformMapped_;
        VkDeviceSize cameraUniformStride_ = 0;
        uint32_t cameraUniformCapacity_ = 0;

        std::vector<VkBuffer> lightBuffers_;
        std::vector<VkDeviceMemory> lightMemories_;
        std::vector<void*> lightMapped_;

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
        std::unordered_map<std::string, uint32_t> normalTextureIndices_;
        std::unordered_map<std::string, uint32_t> ormTextureIndices_;
        VkSampler textureSampler_ = VK_NULL_HANDLE;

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
        VkPipeline oitCompositePipeline_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout oitCompositeSetLayout_ = VK_NULL_HANDLE;
        VkDescriptorPool oitCompositePool_ = VK_NULL_HANDLE;
        VkDescriptorSet oitCompositeSet_ = VK_NULL_HANDLE;
        VkPipelineLayout oitCompositePipelineLayout_ = VK_NULL_HANDLE;
};

Engine::Engine(BasicObject* rootObject, int width, int height, const std::string& title){
    if(rootObject == nullptr){
        throw std::invalid_argument("Engine: rootObject must not be null");
    }

    if(width <= 0 || height <= 0){
        throw std::invalid_argument("Engine: window size must be positive");
    }

    impl = new Impl(rootObject, width, height, title);
}

Engine::~Engine(){
    delete impl;
}

void Engine::update(){
    impl->update();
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

Engine::Impl::Impl(BasicObject* root, int width, int height, const std::string& title) : rootObject_(root){
    try{
        initWindow(width, height, title);
        initVulkan();
    }catch(...){
        cleanup();
        throw;
    }
}

Engine::Impl::~Impl(){
    cleanup();
}

bool Engine::Impl::shouldClose() const{
    return window_ == nullptr || glfwWindowShouldClose(window_);
}

void Engine::Impl::update(){
    glfwPollEvents();
}

void Engine::Impl::initWindow(int width, int height, const std::string& title){
    glfwSetErrorCallback(glfwErrorCallback);

    if(glfwInit() != GLFW_TRUE){
        throw std::runtime_error("GLFW initialization failed");
    }
    glfwInitialized_ = true;

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    window_ = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if(window_ == nullptr){
        throw std::runtime_error("GLFW window creation failed");
    }
}

void Engine::Impl::initVulkan(){
    createInstance();
    setupDebugMessenger();
    createSurface();
    pickPhysicalDevice();
    createLogicalDevice();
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
    application.apiVersion = VK_API_VERSION_1_0;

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

    VkPhysicalDeviceFeatures enabledFeatures{};
    enabledFeatures.independentBlend = VK_TRUE;

    const char* deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    VkDeviceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    createInfo.queueCreateInfoCount = 1;
    createInfo.pQueueCreateInfos = &queueCreateInfo;
    createInfo.pEnabledFeatures = &enabledFeatures;
    createInfo.enabledExtensionCount = 1;
    createInfo.ppEnabledExtensionNames = deviceExtensions;

    checkVk(vkCreateDevice(physicalDevice_, &createInfo, nullptr, &device_), "vkCreateDevice");
    vkGetDeviceQueue(device_, graphicsFamily_, 0, &graphicsQueue_);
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
        shaderConfig.vertexPath = resolveShaderPath(configPath, shaderConfig.vertexFile);
        shaderConfig.fragmentPath = resolveShaderPath(configPath, shaderConfig.fragmentFile);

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
    if(shaderProp.shader.index < shaders_.size()){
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

    shaderProp.shader.index = found->second;
    return found->second;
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
    VkDescriptorSetLayoutBinding bindings[5]{};

    bindings[0].binding = 0;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

    bindings[1].binding = 1;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    bindings[2].binding = 2;
    bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[2].descriptorCount = kMaxTextures;
    bindings[2].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    bindings[3].binding = 3;
    bindings[3].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[3].descriptorCount = kMaxTextures;
    bindings[3].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    bindings[4].binding = 4;
    bindings[4].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[4].descriptorCount = kMaxTextures;
    bindings[4].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    createInfo.bindingCount = 5;
    createInfo.pBindings = bindings;

    checkVk(
        vkCreateDescriptorSetLayout(device_, &createInfo, nullptr, &descriptorSetLayout_),
        "vkCreateDescriptorSetLayout"
    );
}

void Engine::Impl::createShaderPipelines(){
    if(shaders_.empty()){
        throw std::runtime_error("No shader configs were loaded");
    }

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

    shaderPipelines_.clear();
    shaderPipelines_.reserve(shaders_.size());
    transparentShaderPipelines_.clear();
    transparentShaderPipelines_.reserve(shaders_.size());
    transparentBackShaderPipelines_.clear();
    transparentBackShaderPipelines_.reserve(shaders_.size());

    for(const ShaderConfig& shaderConfig : shaders_){
        const std::vector<uint32_t> vertexCode = readSpirv(shaderConfig.vertexPath);
        const std::vector<uint32_t> fragmentCode = readSpirv(shaderConfig.fragmentPath);

        const VkShaderModule vertexShader = createShaderModule(vertexCode.data(), vertexCode.size());
        const VkShaderModule fragmentShader = createShaderModule(fragmentCode.data(), fragmentCode.size());

        VkPipelineShaderStageCreateInfo vertexStage{};
        vertexStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        vertexStage.stage = VK_SHADER_STAGE_VERTEX_BIT;
        vertexStage.module = vertexShader;
        vertexStage.pName = "main";

        VkPipelineShaderStageCreateInfo fragmentStage{};
        fragmentStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        fragmentStage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        fragmentStage.module = fragmentShader;
        fragmentStage.pName = "main";

        const VkPipelineShaderStageCreateInfo shaderStages[] = {vertexStage, fragmentStage};

        VkGraphicsPipelineCreateInfo pipelineInfo{};
        pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pipelineInfo.stageCount = 2;
        pipelineInfo.pStages = shaderStages;
        pipelineInfo.pVertexInputState = &vertexInput;
        pipelineInfo.pInputAssemblyState = &inputAssembly;
        pipelineInfo.pViewportState = &viewportState;
        pipelineInfo.pRasterizationState = &rasterization;
        pipelineInfo.pMultisampleState = &multisampling;
        pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &colorBlending;
        pipelineInfo.pDynamicState = &dynamicState;
        pipelineInfo.layout = pipelineLayout_;
        pipelineInfo.renderPass = renderPass_;
        pipelineInfo.subpass = 0;

        VkPipeline pipeline = VK_NULL_HANDLE;
        colorBlendAttachment.blendEnable = VK_FALSE;
        depthStencil.depthWriteEnable = VK_TRUE;

        checkVk(
            vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline),
            "vkCreateGraphicsPipelines"
        );

        shaderPipelines_.push_back(pipeline);

        VkPipeline transparentBackPipeline = VK_NULL_HANDLE;
        colorBlendAttachment.blendEnable = VK_TRUE;
        depthStencil.depthWriteEnable = VK_TRUE;
        rasterization.cullMode = VK_CULL_MODE_FRONT_BIT;

        checkVk(
            vkCreateGraphicsPipelines(
                device_,
                VK_NULL_HANDLE,
                1,
                &pipelineInfo,
                nullptr,
                &transparentBackPipeline
            ),
            "vkCreateGraphicsPipelines"
        );

        transparentBackShaderPipelines_.push_back(transparentBackPipeline);

        VkPipeline transparentPipeline = VK_NULL_HANDLE;
        rasterization.cullMode = VK_CULL_MODE_BACK_BIT;

        checkVk(
            vkCreateGraphicsPipelines(
                device_,
                VK_NULL_HANDLE,
                1,
                &pipelineInfo,
                nullptr,
                &transparentPipeline
            ),
            "vkCreateGraphicsPipelines"
        );

        transparentShaderPipelines_.push_back(transparentPipeline);
        rasterization.cullMode = VK_CULL_MODE_NONE;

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

    stbi_set_flip_vertically_on_load(1);
}

void Engine::Impl::loadTextures(BasicObject* object){
    const uint8_t whitePixel[4] = {255, 255, 255, 255};
    const uint8_t flatNormal[4] = {128, 128, 255, 255};
    const uint8_t defaultOrm[4] = {255, 255, 0, 255};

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
        for(const MeshMaterial& material : meshProp->mesh.materials){
            if(!material.albedoPath.empty()){
                loadTexture(material.albedoPath, TextureRole::Albedo);
            }

            if(!material.normalPath.empty()){
                loadTexture(material.normalPath, TextureRole::Normal);
            }

            if(!material.ormPath.empty()){
                loadTexture(material.ormPath, TextureRole::Orm);
            }
        }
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

    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(
        reinterpret_cast<const stbi_uc*>(encoded.data()),
        static_cast<int>(encoded.size()),
        &width,
        &height,
        &channels,
        4
    );

    if(pixels == nullptr){
        std::fprintf(stderr, "[engine] failed to decode texture: %s\n", path.c_str());
        return 0;
    }

    const uint32_t textureIndex = uploadTexturePixels(
        reinterpret_cast<const uint8_t*>(pixels),
        width,
        height,
        path,
        role
    );

    stbi_image_free(pixels);
    return textureIndex;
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
        throw std::runtime_error("Too many textures; increase kMaxTextures");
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

void Engine::Impl::destroyTextures(){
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
    normalTextureIndices_.clear();
    ormTextureIndices_.clear();

    if(textureSampler_ != VK_NULL_HANDLE){
        vkDestroySampler(device_, textureSampler_, nullptr);
        textureSampler_ = VK_NULL_HANDLE;
    }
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

void Engine::Impl::destroyOitResources(){
    if(oitPipeline_ != VK_NULL_HANDLE){
        vkDestroyPipeline(device_, oitPipeline_, nullptr);
        oitPipeline_ = VK_NULL_HANDLE;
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
    uint32_t cameraIndex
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
    viewport.width = static_cast<float>(swapchainExtent_.width);
    viewport.height = static_cast<float>(swapchainExtent_.height);
    viewport.maxDepth = 1.0f;
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.extent = swapchainExtent_;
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

    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, oitPipeline_);

    for(const RenderItem& item : items){
        if(item.gpuMesh == nullptr){
            continue;
        }

        for(const GpuSubMesh& subMesh : item.gpuMesh->subMeshes){
            if(!subMesh.transparent || subMesh.indexCount == 0){
                continue;
            }

            const VkBuffer vertexBuffers[] = {item.gpuMesh->vertexBuffer};
            const VkDeviceSize offsets[] = {0};
            vkCmdBindVertexBuffers(commandBuffer, 0, 1, vertexBuffers, offsets);
            vkCmdBindIndexBuffer(
                commandBuffer,
                item.gpuMesh->indexBuffer,
                0,
                VK_INDEX_TYPE_UINT32
            );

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
                pipelineLayout_,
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

void Engine::Impl::recordOitComposite(VkCommandBuffer commandBuffer, uint32_t imageIndex){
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

    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, oitCompositePipeline_);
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
    vkCmdEndRenderPass(commandBuffer);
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
    VkDescriptorPoolSize poolSizes[3]{};
    poolSizes[0].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    poolSizes[0].descriptorCount = kFramesInFlight;
    poolSizes[1].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    poolSizes[1].descriptorCount = kFramesInFlight;
    poolSizes[2].type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSizes[2].descriptorCount = kMaxTextures * kFramesInFlight * 3;

    VkDescriptorPoolCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    createInfo.poolSizeCount = 3;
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
            albedoInfos[textureIndex].sampler = textureSampler_;

            normalInfos[textureIndex].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            normalInfos[textureIndex].imageView = normal.view;
            normalInfos[textureIndex].sampler = textureSampler_;

            ormInfos[textureIndex].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            ormInfos[textureIndex].imageView = orm.view;
            ormInfos[textureIndex].sampler = textureSampler_;
        }

        VkWriteDescriptorSet writes[5]{};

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
        writes[2].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[2].descriptorCount = kMaxTextures;
        writes[2].pImageInfo = albedoInfos.data();

        writes[3].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[3].dstSet = descriptorSets_[index];
        writes[3].dstBinding = 3;
        writes[3].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[3].descriptorCount = kMaxTextures;
        writes[3].pImageInfo = normalInfos.data();

        writes[4].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[4].dstSet = descriptorSets_[index];
        writes[4].dstBinding = 4;
        writes[4].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[4].descriptorCount = kMaxTextures;
        writes[4].pImageInfo = ormInfos.data();

        vkUpdateDescriptorSets(device_, 5, writes, 0, nullptr);
    }
}

void Engine::Impl::createCommandBuffers(){
    commandBuffers_.resize(kFramesInFlight, VK_NULL_HANDLE);

    VkCommandBufferAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocateInfo.commandPool = commandPool_;
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandBufferCount = kFramesInFlight;

    checkVk(vkAllocateCommandBuffers(device_, &allocateInfo, commandBuffers_.data()), "vkAllocateCommandBuffers");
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

void Engine::Impl::recreateSwapchain(){
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window_, &width, &height);

    if(width == 0 || height == 0){
        return;
    }

    checkVk(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle");

    destroySyncObjects();
    destroyOitResources();
    cleanupSwapchain();
    createSwapchain();
    createImageViews();
    createDepthResources();
    createFramebuffers();
    createOitResources();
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

void Engine::Impl::cleanup(){
    if(device_ != VK_NULL_HANDLE){
        vkDeviceWaitIdle(device_);

        destroySyncObjects();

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
        }
        meshes_.clear();

        if(descriptorPool_ != VK_NULL_HANDLE){
            vkDestroyDescriptorPool(device_, descriptorPool_, nullptr);
            descriptorPool_ = VK_NULL_HANDLE;
        }

        destroyTextures();

        destroyOitResources();

        destroyFrameUniformBuffers();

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

        if(pipelineLayout_ != VK_NULL_HANDLE){
            vkDestroyPipelineLayout(device_, pipelineLayout_, nullptr);
            pipelineLayout_ = VK_NULL_HANDLE;
        }

        if(descriptorSetLayout_ != VK_NULL_HANDLE){
            vkDestroyDescriptorSetLayout(device_, descriptorSetLayout_, nullptr);
            descriptorSetLayout_ = VK_NULL_HANDLE;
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

    collectRenderItems(rootObject_, glm::mat4(1.0f), items, cameras, lights);

    if(cameras.empty()){
        Camera fallbackCamera;
        fallbackCamera.farPlane = 100.0;

        CameraView fallbackView{};
        fallbackView.camera = fallbackCamera;
        fallbackView.worldMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, 4.0f));
        cameras.push_back(fallbackView);

        if(!warnedNoCamera_){
            std::fprintf(stderr, "[engine] no camera in the scene; using the default camera\n");
            warnedNoCamera_ = true;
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

    if(gpuLights.empty()){
        GpuLight defaultLight{};
        defaultLight.positionOrDirection = glm::vec4(glm::normalize(glm::vec3(0.45f, 0.85f, 0.55f)), 0.0f);
        defaultLight.colorAndIntensity = glm::vec4(1.0f);
        defaultLight.params = glm::vec4(0.0f);
        gpuLights.push_back(defaultLight);
    }

    for(RenderItem& item : items){
        item.gpuMesh = &ensureMesh(item.object);
    }

    ensureCameraUniformCapacity(static_cast<uint32_t>(cameras.size()));

    const float aspect = static_cast<float>(swapchainExtent_.width) / static_cast<float>(swapchainExtent_.height);
    std::vector<CameraUniform> cameraUniforms;
    cameraUniforms.reserve(cameras.size());

    for(const CameraView& cameraView : cameras){
        const Camera& camera = cameraView.camera;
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
        cameraUniforms.push_back(cameraUniform);
    }

    checkVk(
        vkWaitForFences(device_, 1, &inFlightFences_[currentFrame_], VK_TRUE, std::numeric_limits<uint64_t>::max()),
        "vkWaitForFences"
    );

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
    recordCommandBuffer(
        commandBuffers_[currentFrame_],
        imageIndex,
        items,
        cameras
    );

    const VkSemaphore waitSemaphores[] = {imageAvailableSemaphores_[currentFrame_]};
    const VkPipelineStageFlags waitStages[] = {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT};

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = waitSemaphores;
    submitInfo.pWaitDstStageMask = waitStages;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffers_[currentFrame_];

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
    const std::vector<CameraView>& cameras
){
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;

    checkVk(vkBeginCommandBuffer(commandBuffer, &beginInfo), "vkBeginCommandBuffer");

    VkClearValue clearValues[2]{};
    clearValues[0].color.float32[0] = 0.04f;
    clearValues[0].color.float32[1] = 0.05f;
    clearValues[0].color.float32[2] = 0.08f;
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

    // Each camera renders the full viewport in order. Overlapping views are UB.
    for(uint32_t cameraIndex = 0; cameraIndex < cameras.size(); ++cameraIndex){
        if(cameraIndex > 0){
            VkClearAttachment clearAttachment{};
            clearAttachment.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
            clearAttachment.clearValue.depthStencil.depth = 1.0f;
            clearAttachment.clearValue.depthStencil.stencil = 0;

            VkClearRect clearRect{};
            clearRect.rect.offset = {0, 0};
            clearRect.rect.extent = swapchainExtent_;
            clearRect.baseArrayLayer = 0;
            clearRect.layerCount = 1;

            vkCmdClearAttachments(commandBuffer, 1, &clearAttachment, 1, &clearRect);
        }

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

        // Draw the DFS-ordered list in adjacent same-shader runs.
        size_t itemIndex = 0;

        while(itemIndex < items.size()){
            const size_t shaderIndex = items[itemIndex].shaderIndex;

            if(shaderIndex >= shaderPipelines_.size()){
                ++itemIndex;
                continue;
            }

            vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, shaderPipelines_[shaderIndex]);

            while(itemIndex < items.size() && items[itemIndex].shaderIndex == shaderIndex){
                const RenderItem& item = items[itemIndex];

                if(item.gpuMesh != nullptr && !item.gpuMesh->subMeshes.empty()){
                    const VkBuffer vertexBuffers[] = {item.gpuMesh->vertexBuffer};
                    const VkDeviceSize offsets[] = {0};
                    vkCmdBindVertexBuffers(commandBuffer, 0, 1, vertexBuffers, offsets);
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
                            pipelineLayout_,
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

                ++itemIndex;
            }
        }
    }

    vkCmdEndRenderPass(commandBuffer);

    if(!cameras.empty()){
        recordOitPass(
            commandBuffer,
            items,
            static_cast<uint32_t>(cameras.size() - 1)
        );
        recordOitComposite(commandBuffer, imageIndex);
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

    const glm::mat4 worldMatrix = parentMatrix * toMatrix(object->transform);

    if(CameraProp* cameraProp = dynamic_cast<CameraProp*>(object)){
        CameraView cameraView{};
        cameraView.camera = cameraProp->camera;
        cameraView.worldMatrix = worldMatrix;
        cameras.push_back(cameraView);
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
    vertices.reserve(mesh.faces.size() * 3);
    indices.reserve(mesh.faces.size() * 3);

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
            gpuSubMesh.alphaCutoff = material.alphaMode == AlphaMode::Blend
                ? 0.0f
                : material.alphaCutoff;

            if(!material.albedoPath.empty()){
                const auto texture = albedoTextureIndices_.find(material.albedoPath);

                if(texture != albedoTextureIndices_.end()){
                    gpuSubMesh.albedoIndex = texture->second;
                }
            }

            if(!material.normalPath.empty()){
                const auto texture = normalTextureIndices_.find(material.normalPath);

                if(texture != normalTextureIndices_.end()){
                    gpuSubMesh.normalIndex = texture->second;
                }
            }

            if(!material.ormPath.empty()){
                const auto texture = ormTextureIndices_.find(material.ormPath);

                if(texture != ormTextureIndices_.end()){
                    gpuSubMesh.ormIndex = texture->second;
                }
            }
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
