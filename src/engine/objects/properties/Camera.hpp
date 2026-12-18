#ifndef OBJECT_PROPERTIES_CAMERA_HPP
#define OBJECT_PROPERTIES_CAMERA_HPP

#include "../Utils.hpp"

#include <string>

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
};

class CameraProp {
    public:
        Camera camera;
};

#endif
