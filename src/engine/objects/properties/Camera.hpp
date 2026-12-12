#ifndef OBJECT_PROPERTIES_CAMERA_HPP
#define OBJECT_PROPERTIES_CAMERA_HPP

#include "../Utils.hpp"

class Camera {
    public:
        // Vertical field of view in radians. The camera looks down its local -Z.
        double fov = 1.0471975511965976;
        double nearPlane = 0.1;
        double farPlane = 1000.0;
        Vec2 screenPosition = {0.0, 0.0};
};

class CameraProp {
    public:
        Camera camera;
};

#endif
