#ifndef OBJECT_PROPERTIES_SVGPROP_HPP
#define OBJECT_PROPERTIES_SVGPROP_HPP

#include "../Utils.hpp"

#include <string>

// 2D SVG image drawn into the owning Transform2D rectangle. The source is a
// .svg file relative to Assets/Images. The initial vector path stretches the
// SVG viewBox to the target rectangle and multiplies color into the result.
class SvgProp {
    public:
        std::string source;
        Vec4 color = {1.0, 1.0, 1.0, 1.0};
};

#endif
