#ifndef OBJECT_PROPERTIES_SHADER_HPP
#define OBJECT_PROPERTIES_SHADER_HPP

#include <cstddef>
#include <string>

constexpr size_t kInvalidShaderIndex = static_cast<size_t>(-1);

class Shader {
    public:
        // JSON config file used to resolve the index when the scene is loaded.
        std::string configFile;

        // Index into the engine's shader vector. Rendering uses only this index.
        size_t index = kInvalidShaderIndex;
};

class ShaderProp {
    public:
        Shader shader;
};

#endif
