#include "Spin.hpp"

#include <engine/objects/BasicObject.hpp>

#include <cmath>

void Spin::onUpdate(double deltaSeconds){
    BasicObject* object = owner();
    if(object == nullptr){
        return;
    }

    const double angle = deltaSeconds * 0.8;
    const double halfAngle = angle * 0.5;
    const double s = std::sin(halfAngle);
    const double c = std::cos(halfAngle);

    const double x = object->transform.rotate.x;
    const double y = object->transform.rotate.y;
    const double z = object->transform.rotate.z;
    const double w = object->transform.rotate.w;

    // Quaternion multiply (0, s, 0, c) * (x, y, z, w), i.e. rotate around
    // world Y by `angle`.
    object->transform.rotate.x = c * x + s * z;
    object->transform.rotate.y = c * y + s * w;
    object->transform.rotate.z = c * z - s * x;
    object->transform.rotate.w = c * w - s * y;
}
