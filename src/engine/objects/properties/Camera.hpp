#ifndef OBJECT_PROPERTIES_CAMERA_HPP
#define OBJECT_PROPERTIES_CAMERA_HPP

#include "../Utils.hpp"

#include <string>

enum class SkyboxMode {
    SolidColor,
    Cubemap,
    Shader
};

class Camera {
    public:
        // Vertical field of view in radians. The camera looks down its local -Z.
        double fov = 1.0471975511965976;
        double nearPlane = 0.1;
        double farPlane = 1000.0;
        Vec2 screenPosition = {0.0, 0.0};

        // Renderer properties belong to the camera, not the Engine.
        bool rayTracing = false;
        // Integer supersampling factor: 1 = off, 2 = 2x2 = 4 rays per pixel.
        int rayTracingSupersampling = 1;
        // Shader config under Assets/Shaders; empty uses the built-in
        // ray-tracing shader.
        std::string raytracingShader;

        // Per-camera skybox settings.
        SkyboxMode skyboxMode = SkyboxMode::SolidColor;
        // Relative to Assets/Skyboxes. Cubemap or shader definition JSON.
        std::string skybox;
        // Passed unchanged to the skybox shader; units are user-defined.
        int skyboxTime = 0;
        int skyboxVariant = 0;
        // Always the base background; alpha 0 is transparent.
        Vec4 clearColor = {0.0, 0.0, 0.0, 0.0};
};

class CameraProp {
    public:
        Camera camera;
};

#endif
