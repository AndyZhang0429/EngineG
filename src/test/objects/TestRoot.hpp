#ifndef TEST_OBJECTS_TESTROOT_HPP
#define TEST_OBJECTS_TESTROOT_HPP

#include <engine/objects/BasicObject.hpp>

#include "TestCamera.hpp"
#include "TestLight.hpp"
#include "TestObject.hpp"

class TestRoot : public BasicObject {
    public:
        TestCamera camera;
        TestLight light;
        TestObject testObject;
        TestObject modelObject;
        TestObject flatObject{"flat.json"};

        // includeDebugObjects keeps the original cube scene as an optional test.
        explicit TestRoot(bool includeDebugObjects = true){
            // The children are owned as members and referenced by the scene list.
            const_children.push_back(&camera);
            const_children.push_back(&light);
            const_children.push_back(&modelObject);

            if(includeDebugObjects){
                const_children.push_back(&testObject);
                const_children.push_back(&flatObject);
            }
        }
};

#endif
