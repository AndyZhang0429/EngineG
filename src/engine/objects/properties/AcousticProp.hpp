#ifndef OBJECT_PROPERTIES_ACOUSTICPROP_HPP
#define OBJECT_PROPERTIES_ACOUSTICPROP_HPP

#include <array>

// Makes an object participate in acoustic ray tracing. Objects without this
// component are transparent to sound.
class AcousticProp {
    public:
        enum class Geometry {
            Auto,
            Mesh,
            Box
        };

        bool enabled = true;
        Geometry geometry = Geometry::Auto;
        // Low (< 500 Hz), mid (500-2000 Hz), high (> 2000 Hz).
        std::array<float, 3> absorption = {0.15f, 0.15f, 0.15f};
        std::array<float, 3> transmission = {0.0f, 0.0f, 0.0f};
        float scattering = 0.2f;
};

#endif
