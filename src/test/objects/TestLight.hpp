#ifndef TEST_OBJECTS_TESTLIGHT_HPP
#define TEST_OBJECTS_TESTLIGHT_HPP

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Light.hpp>

class TestLight : public BasicObject, registerProperty(LightProp) {
    public:
        TestLight(){
            light.type = LightType::Point;
            light.color = {1.0, 0.95, 0.85};
            light.intensity = 2.0;
            light.range = 15.0;
        }
};

#endif
