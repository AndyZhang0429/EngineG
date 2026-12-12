#ifndef OBJECT_PROPERTIES_LIGHT_HPP
#define OBJECT_PROPERTIES_LIGHT_HPP

#include "../Utils.hpp"

enum class LightType {
    Directional,
    Point
};

class Light {
    public:
        // Directional lights emit along the object's local -Z axis.
        LightType type = LightType::Directional;
        Vec3 color = {1.0, 1.0, 1.0};
        double intensity = 1.0;

        // Point-light attenuation range. Ignored by directional lights.
        double range = 10.0;
};

class LightProp {
    public:
        Light light;
};

#endif
