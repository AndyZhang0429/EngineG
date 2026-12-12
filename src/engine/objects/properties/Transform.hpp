#ifndef OBJECT_PROPERTIES_TRANSFORM_HPP
#define OBJECT_PROPERTIES_TRANSFORM_HPP

#include "../Utils.hpp"

class Transform {
    public:
        Vec3 translate = {0.0, 0.0, 0.0};
        // Quaternion in (x, y, z, w) order. w = 1 is the identity rotation.
        Vec4 rotate = {0.0, 0.0, 0.0, 1.0};
        Vec3 scale = {1.0, 1.0, 1.0};
};

class TransformProp {
    public:
        Transform transform;
};

#endif
