#ifndef TEST_OBJECTS_TESTCAMERA_HPP
#define TEST_OBJECTS_TESTCAMERA_HPP

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Camera.hpp>
#include <engine/objects/properties/GraphicPipeInput.hpp>

#include "CameraOrbit.hpp"
#include "CameraInitScript.hpp"

class TestCamera : public BasicObject,
                   registerProperty(CameraProp),
                   registerProperty(GraphicPipeInputProp),
                   registerProperty(CameraOrbit) {
    public:
        using BasicObject::onUpdate;
        using BasicObject::onRender;

        TestCamera(){
            initScript.setOwner(this);
            registerBehavior(&initScript);

            cameraOrbit.setOwner(this);
            registerBehavior(&cameraOrbit);
        }

    private:
        CameraInitScript initScript;
        CameraOrbit cameraOrbit;
};

#endif
