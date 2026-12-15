#ifndef OBJECT_PROPERTIES_RECT2D_HPP
#define OBJECT_PROPERTIES_RECT2D_HPP

#include "../Utils.hpp"

// Solid-color screen rectangle. The rectangle is positioned and sized by the
// object's Transform2D; its z is the 2D render order.
class Rect2DProp {
    public:
        Vec4 color = {1.0, 1.0, 1.0, 1.0};
};

#endif
