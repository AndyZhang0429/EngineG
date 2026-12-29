#ifndef OBJECT_PROPERTIES_SPRITEPROP_HPP
#define OBJECT_PROPERTIES_SPRITEPROP_HPP

#include "../Utils.hpp"

#include <string>

// 2D image drawn into the owning Transform2D rectangle. The source is relative
// to Assets/Images. uv is the normalized [u0, v0, u1, v1] source sub-rectangle.
class SpriteProp {
    public:
        enum class Filter {
            Linear,
            Nearest
        };

        std::string source;
        Vec4 color = {1.0, 1.0, 1.0, 1.0};
        Vec4 uv = {0.0, 0.0, 1.0, 1.0};
        Filter filter = Filter::Linear;
        bool flipX = false;
        bool flipY = false;
};

#endif
