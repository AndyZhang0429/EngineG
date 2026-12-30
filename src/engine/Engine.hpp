#ifndef ENGINE_HPP
#define ENGINE_HPP

#include "PipelineMappingGraph.hpp"
#include "audio/AudioGraph.hpp"
#include "EngineProperties.hpp"

#include <vulkan/vulkan.h>

#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

class BasicObject;
class BasicObject2D;
class AudioControl;
class Pipe;
struct GLFWwindow;

// Public rendering seam used by the editor to host an ImGui overlay without
// reaching into Engine internals. The handles stay valid for the lifetime of
// the Engine; the UI render pass is the pass that receives the final 2D/UI
// layer and the editor overlay.
struct EngineRenderContext {
    GLFWwindow* window = nullptr;
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue graphicsQueue = VK_NULL_HANDLE;
    uint32_t graphicsFamily = 0;
    VkRenderPass uiRenderPass = VK_NULL_HANDLE;
    VkFormat swapchainFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D swapchainExtent = {0, 0};
    uint32_t swapchainImageCount = 0;
};

struct MouseState {
    double x = 0.0;
    double y = 0.0;
    double deltaX = 0.0;
    double deltaY = 0.0;
    double scrollX = 0.0;
    double scrollY = 0.0;
};

class Engine {
    public:
        // Mirrors GLFW's keyboard key tokens (except GLFW_KEY_UNKNOWN), so
        // every physical key the engine window receives can be queried.
        enum class Key {
            Space,
            Apostrophe,
            Comma,
            Minus,
            Period,
            Slash,
            Digit0,
            Digit1,
            Digit2,
            Digit3,
            Digit4,
            Digit5,
            Digit6,
            Digit7,
            Digit8,
            Digit9,
            Semicolon,
            Equal,
            A,
            B,
            C,
            D,
            E,
            F,
            G,
            H,
            I,
            J,
            K,
            L,
            M,
            N,
            O,
            P,
            Q,
            R,
            S,
            T,
            U,
            V,
            W,
            X,
            Y,
            Z,
            LeftBracket,
            Backslash,
            RightBracket,
            GraveAccent,
            World1,
            World2,
            Escape,
            Enter,
            Tab,
            Backspace,
            Insert,
            Delete,
            Right,
            Left,
            Down,
            Up,
            PageUp,
            PageDown,
            Home,
            End,
            CapsLock,
            ScrollLock,
            NumLock,
            PrintScreen,
            Pause,
            F1,
            F2,
            F3,
            F4,
            F5,
            F6,
            F7,
            F8,
            F9,
            F10,
            F11,
            F12,
            F13,
            F14,
            F15,
            F16,
            F17,
            F18,
            F19,
            F20,
            F21,
            F22,
            F23,
            F24,
            F25,
            Keypad0,
            Keypad1,
            Keypad2,
            Keypad3,
            Keypad4,
            Keypad5,
            Keypad6,
            Keypad7,
            Keypad8,
            Keypad9,
            KeypadDecimal,
            KeypadDivide,
            KeypadMultiply,
            KeypadSubtract,
            KeypadAdd,
            KeypadEnter,
            KeypadEqual,
            LeftShift,
            LeftControl,
            LeftAlt,
            LeftSuper,
            RightShift,
            RightControl,
            RightAlt,
            RightSuper,
            Menu
        };

        enum class MouseButton {
            Left,
            Middle,
            Right
        };
        // rootObject is borrowed and acts as the world origin. Every CameraProp in
        // its tree renders the scene in order; MeshProp objects are drawn only when
        // they also carry a resolved ShaderProp. Mesh submeshes use their
        // MeshMaterial albedo textures when available. Every LightProp contributes
        // to lighting; overlapping camera views are undefined.
        Engine(BasicObject* rootObject, int width = 1280, int height = 720, const std::string& title = "EngineG");
        // Adds an independent 2D hierarchy. A 2D Canvas can bind a 3D camera
        // and renders that camera into its Transform2D rectangle.
        Engine(
            BasicObject* rootObject,
            BasicObject2D* root2D,
            int width = 1280,
            int height = 720,
            const std::string& title = "EngineG"
        );
        // Preferred constructors for generated projects: window defaults,
        // audio defaults and (in the future) other engine properties come from
        // the project's EngineProperties.
        Engine(BasicObject* rootObject, BasicObject2D* root2D, const EngineProperties& properties);
        Engine(BasicObject* rootObject, const EngineProperties& properties);
        ~Engine();

        Engine(const Engine&) = delete;
        Engine& operator=(const Engine&) = delete;

        // Renderer selection lives on each Camera (rayTracing /
        // rayTracingSupersampling / raytracingShader). Raster views keep using
        // their objects' shader; ray-traced views use the camera's optional
        // raytracingShader config (empty selects the built-in rt.comp).
        // Both raster and ray-tracing pipelines are created at engine startup.
        // The built-in ray tracer uses hardware ray queries/acceleration
        // structures when available, and otherwise falls back to software
        // triangle intersection in rt.comp.
        bool rayTracingAvailable() const;
        // Maximum number of material textures bound per role (albedo, normal,
        // orm). Must match the built-in shader array sizes.
        static constexpr uint32_t materialTextureLimit = 32;

        bool shouldClose() const;
        // Pumps window events and advances one variable-delta logic step.
        void update();
        // Advances one logic step with an explicit delta. Use this from a
        // fixed-timestep logic loop.
        void update(double deltaSeconds);
        // Pumps window events without advancing logic. Pair with advance() to
        // drive fixed-timestep logic while keeping the host UI responsive.
        void pollEvents();
        // Advances one logic step with an explicit delta without pumping
        // events. Transient input is cleared after the step.
        void advance(double deltaSeconds);
        // Freezes object and 2D updates while window events and rendering keep
        // running. Used by the editor's Game preview Start/Stop controls.
        void setPaused(bool paused);
        bool isPaused() const;
        void render();
        BasicObject* rootObject() const;
        BasicObject2D* root2D() const;

        // Read-only startup properties. Runtime window changes and audio
        // control changes never write back to this value.
        const EngineProperties& properties() const;
        const EngineGraphicsProperties& graphics() const;
        // Global audio controls (master volume, mute, bus gains, acoustics).
        // Safe no-ops when audio is disabled because no device was available.
        AudioControl& audio();
        const AudioControl& audio() const;

        GLFWwindow* window() const;
        EngineRenderContext renderContext() const;

        // Called inside the UI render pass after the engine's 2D rectangles.
        // The editor installs an ImGui renderer here. Only one overlay is
        // supported.
        using UiOverlay = std::function<void(VkCommandBuffer)>;
        void setUiOverlay(UiOverlay overlay);

        // Rebuilds GPU mesh/texture caches from the current object tree. Call
        // after adding, removing or editing objects and before the next
        // update/render pass.
        void reloadSceneAssets();
        // True when the last scene asset load exceeded materialTextureLimit.
        // Excess textures use the fallback texture.
        bool hasTextureLimitWarning() const;
        // Objects whose material textures were replaced by fallback textures
        // during the last scene asset load.
        const std::vector<const BasicObject*>& textureLimitObjects() const;

        // Swaps the active 3D/2D roots (used by the editor's Scene/Game
        // preview switch). The caller should call reloadSceneAssets() before
        // the next update/render pass. Preview roots must outlive the Engine.
        void setSceneRoots(BasicObject* root3D, BasicObject2D* root2D);

        // Optional editor/preview camera that is not part of the scene object
        // tree. When ignoreSceneCameras is true, scene cameras are ignored for
        // this frame (Scene preview).
        void setPreviewCamera(
            BasicObject* camera,
            bool ignoreSceneCameras = true
        );

        // Maps the engine's normalized project UI/camera viewport space into a
        // sub-rectangle of the window. (0,0,1,1) is the normal full-window
        // mapping; the editor uses this to render the running project inside
        // the Game dock window.
        void setContentViewport(
            float x,
            float y,
            float width,
            float height
        );

        // Validated mapping graph supplied by the editor or generated project.
        // Its nodes reference existing scene objects; the renderer never
        // creates cameras. Image links map camera outputs to canvas inputs with
        // dynamic canvas sizes (stretched to the target rectangle).
        void setPipelineMappingGraph(const PipelineMappingGraph& graph);
        // Generated audio graph for this scene (mirrors setPipelineMappingGraph).
        // When it contains no links, the authored pipeline buses are used.
        void setAudioGraph(const AudioGraph& graph);
        // Authored global audio settings: sample rate, voice limit, acoustics
        // and Doppler. Generated projects and the editor preview supply this
        // alongside the audio graph; changes restart audio with the new values.
        void setAudioPipeline(const AudioPipeline& pipeline);
        // Root used to resolve ImageSource nodes from Assets/Images when the
        // editor runs a generated project in-process.
        void setImageAssetRoot(const std::string& root);

        // Pipes discovered in the scene plus any pipes registered by the user.
        std::vector<Pipe*> pipes;

        bool isKeyDown(Key key) const;
        bool isKeyPressed(Key key) const;
        bool isMouseButtonDown(MouseButton button) const;
        bool isMouseButtonPressed(MouseButton button) const;
        const MouseState& mouseState() const;

    private:
        void initialize(
            BasicObject* rootObject,
            BasicObject2D* root2D,
            const EngineProperties& properties
        );

        class Impl;

        Impl* impl = nullptr;
        EngineProperties properties_;
        mutable std::recursive_mutex sceneMutex_;
};

namespace engineg {

// Project asset root (the directory that contains Audio/, Images, Models,
// Shaders, ...). Generated projects and the editor set this before creating
// scene objects / Engine. An empty value falls back to <cwd>/Assets when it
// exists, otherwise <cwd>.
void setAssetRoot(const std::filesystem::path& root);
std::filesystem::path assetRoot();

} // namespace engineg

#endif
