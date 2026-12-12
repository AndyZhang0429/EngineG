#ifndef TEST_OBJECTS_TESTOBJECT_HPP
#define TEST_OBJECTS_TESTOBJECT_HPP

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Mesh.hpp>
#include <engine/objects/properties/Shader.hpp>

#include <string>

class TestObject : public BasicObject, registerProperty(MeshProp), registerProperty(ShaderProp) {
    public:
        explicit TestObject(const std::string& shaderConfigFile = "mesh.json"){
            shader.configFile = shaderConfigFile;

            mesh.vertices = {
                {-0.6, -0.6, -0.6},
                {0.6, -0.6, -0.6},
                {0.6, 0.6, -0.6},
                {-0.6, 0.6, -0.6},
                {-0.6, -0.6, 0.6},
                {0.6, -0.6, 0.6},
                {0.6, 0.6, 0.6},
                {-0.6, 0.6, 0.6}
            };

            mesh.faces = {
                {4, 5, 6},
                {4, 6, 7},
                {1, 0, 3},
                {1, 3, 2},
                {0, 4, 7},
                {0, 7, 3},
                {5, 1, 2},
                {5, 2, 6},
                {7, 6, 2},
                {7, 2, 3},
                {0, 1, 5},
                {0, 5, 4}
            };

            mesh.color = {0.85, 0.52, 0.28};
        }
};

#endif
