#ifndef TEST_OBJECTS_TESTLIGHT_HPP
#define TEST_OBJECTS_TESTLIGHT_HPP

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Light.hpp>

#include "PointLightInitScript.hpp"
#include "DirectionalLightInitScript.hpp"

class TestLight : public BasicObject, registerProperty(LightProp) {
};

class TestPointLight : public TestLight {
    public:
        TestPointLight(){
            initScript.setOwner(this);
            registerBehavior(&initScript);
        }

    private:
        PointLightInitScript initScript;
};

class TestDirectionalLight : public TestLight {
    public:
        TestDirectionalLight(){
            initScript.setOwner(this);
            registerBehavior(&initScript);
        }

    private:
        DirectionalLightInitScript initScript;
};

#endif
