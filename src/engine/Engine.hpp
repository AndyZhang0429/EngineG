#ifndef ENGINE_HPP
#define ENGINE_HPP

#include <string>

class BasicObject;

class Engine {
    public:
        // rootObject is borrowed and acts as the world origin. Every CameraProp in
        // its tree renders the scene in order; MeshProp objects are drawn only when
        // they also carry a resolved ShaderProp. Mesh submeshes use their
        // MeshMaterial albedo textures when available. Every LightProp contributes
        // to lighting; overlapping camera views are undefined.
        Engine(BasicObject* rootObject, int width = 1280, int height = 720, const std::string& title = "EngineG");
        ~Engine();

        Engine(const Engine&) = delete;
        Engine& operator=(const Engine&) = delete;

        bool shouldClose() const;
        // Pumps window events. The caller drives the shouldClose/update/render loop.
        void update();
        void render();
        BasicObject* rootObject() const;

    private:
        class Impl;

        Impl* impl = nullptr;
};

#endif
