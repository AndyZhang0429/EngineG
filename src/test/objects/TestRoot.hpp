#ifndef TEST_OBJECTS_TESTROOT_HPP
#define TEST_OBJECTS_TESTROOT_HPP

#include <engine/objects/BasicObject.hpp>

#include "TestCamera.hpp"
#include "TestLight.hpp"
#include "TestObject.hpp"
#include "ToggleRendererBehavior.hpp"
#include "LogicFpsBehavior.hpp"
#include "RenderTimeBehavior.hpp"
#include "RootInitScript.hpp"

class TestRoot : public BasicObject {
    public:
        TestCamera camera;
        TestPointLight light;
        TestDirectionalLight directionalLight;
        TestModelObject modelObject;
        ToggleRendererBehavior rendererToggle;
        LogicFpsBehavior logicFps;
        RenderTimeBehavior renderTime;
        RootInitScript initScript;

        TestRoot(){
            rendererToggle.setOwner(this);
            registerBehavior(&rendererToggle);
            logicFps.setOwner(this);
            registerBehavior(&logicFps);
            renderTime.setOwner(this);
            registerBehavior(&renderTime);
            initScript.setOwner(this);
            registerBehavior(&initScript);

            // The children are owned as members and referenced by the scene list.
            const_children.push_back(&camera);
            const_children.push_back(&light);
            const_children.push_back(&directionalLight);
            const_children.push_back(&modelObject);
        }
};

#endif
