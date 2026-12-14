#ifndef TEST_OBJECTS_TESTCAMERA_HPP
#define TEST_OBJECTS_TESTCAMERA_HPP

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Camera.hpp>

#include "CameraOrbit.hpp"

class TestCamera : public BasicObject, registerProperty(CameraProp), registerProperty(CameraOrbit) {
    public:
        using BasicObject::onUpdate;
        using BasicObject::onRender;

        TestCamera(){
            camera.fov = 1.0471975511965976;
            camera.nearPlane = 0.1;
            camera.farPlane = 100.0;

            cameraOrbit.setOwner(this);
            registerBehavior(&cameraOrbit);
        }

    private:
        CameraOrbit cameraOrbit;
};

#endif
