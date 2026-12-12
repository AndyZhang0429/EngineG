#ifndef TEST_OBJECTS_TESTCAMERA_HPP
#define TEST_OBJECTS_TESTCAMERA_HPP

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Camera.hpp>

class TestCamera : public BasicObject, registerProperty(CameraProp) {
    public:
        TestCamera(){
            camera.fov = 1.0471975511965976;
            camera.nearPlane = 0.1;
            camera.farPlane = 100.0;
        }
};

#endif
