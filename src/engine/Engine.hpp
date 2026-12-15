#ifndef ENGINE_HPP
#define ENGINE_HPP

#include <mutex>
#include <string>
#include <vector>

class BasicObject;
class BasicObject2D;
class Pipe;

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
        enum class Key {
            Enter,
            Escape,
            Space,
            Left,
            Right,
            Up,
            Down,
            W,
            A,
            S,
            D,
            R,
            F1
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
        ~Engine();

        Engine(const Engine&) = delete;
        Engine& operator=(const Engine&) = delete;

        // Renderer selection lives on Camera (rayTracing / supersampling).
        // Both raster and ray-tracing pipelines are created at engine startup.
        bool rayTracingAvailable() const;

        bool shouldClose() const;
        // Pumps window events and advances one variable-delta logic step.
        void update();
        // Advances one logic step with an explicit delta. Use this from a
        // fixed-timestep logic loop.
        void update(double deltaSeconds);
        void render();
        BasicObject* rootObject() const;

        // Pipes discovered in the scene plus any pipes registered by the user.
        std::vector<Pipe*> pipes;

        bool isKeyDown(Key key) const;
        bool isKeyPressed(Key key) const;
        bool isMouseButtonDown(MouseButton button) const;
        bool isMouseButtonPressed(MouseButton button) const;
        const MouseState& mouseState() const;

    private:
        class Impl;

        Impl* impl = nullptr;
        mutable std::recursive_mutex sceneMutex_;
};

#endif
