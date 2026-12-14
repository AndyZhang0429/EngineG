#ifndef ENGINE_HPP
#define ENGINE_HPP

#include <mutex>
#include <string>

class BasicObject;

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
        ~Engine();

        Engine(const Engine&) = delete;
        Engine& operator=(const Engine&) = delete;

        // false: raster pipeline, true: ray-tracing pipeline.
        // The value is sampled once per render(); a change switches pipelines.
        bool rayTracing = false;
        // Enables 2x2 subpixel rays in the compute ray tracer.
        bool rayTracingSupersampling = false;

        bool shouldClose() const;
        // Pumps window events and advances one variable-delta logic step.
        void update();
        // Advances one logic step with an explicit delta. Use this from a
        // fixed-timestep logic loop.
        void update(double deltaSeconds);
        void render();
        BasicObject* rootObject() const;

        void setRayTracingEnabled(bool enabled);
        bool rayTracingEnabled() const;
        bool rayTracingAvailable() const;

        bool isKeyDown(Key key) const;
        bool isKeyPressed(Key key) const;
        bool isMouseButtonDown(MouseButton button) const;
        bool isMouseButtonPressed(MouseButton button) const;
        const MouseState& mouseState() const;

        // Runs scene mutations under the same lock used by render().
        // Any transform/material/tree mutation that can run concurrently with
        // rendering must happen inside this callback.
        template<typename Function>
        void updateScene(Function&& function){
            std::lock_guard<std::recursive_mutex> lock(sceneMutex_);
            function();
        }

    private:
        class Impl;

        Impl* impl = nullptr;
        mutable std::recursive_mutex sceneMutex_;
};

#endif
