#ifndef TEST_OBJECTS_TESTPANEL2D_HPP
#define TEST_OBJECTS_TESTPANEL2D_HPP

#include <engine/objects/BasicObject2D.hpp>
#include <engine/objects/properties/Rect2D.hpp>

#include "PanelInitScript.hpp"

class TestPanel2D : public BasicObject2D, registerProperty(Rect2DProp) {
    public:
        TestPanel2D(){
            initScript.setOwner(this);
            registerBehavior(&initScript);
        }

    private:
        PanelInitScript initScript;
};

#endif
