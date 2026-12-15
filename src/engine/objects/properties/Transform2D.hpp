#ifndef OBJECT_PROPERTIES_TRANSFORM2D_HPP
#define OBJECT_PROPERTIES_TRANSFORM2D_HPP

#include "../Utils.hpp"

// Screen-space 2D transform.
//
// x/y are normalized coordinates relative to the top-left corner of the
// render target. z is the render order (ascending); equal z values are
// undefined behavior. width/height are normalized too.
struct Transform2D {
    Vec3 position = {0.0, 0.0, 0.0};
    double width = 1.0;
    double height = 1.0;
};

class Transform2DProp {
    public:
        Transform2D transform2D;
};

#endif
