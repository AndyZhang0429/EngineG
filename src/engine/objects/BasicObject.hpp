#ifndef OBJECT_BASICOBJECT_HPP
#define OBJECT_BASICOBJECT_HPP

#include "properties/Transform.hpp"

#include <cstdint>
#include <vector>

#define registerProperty(prop) virtual public prop

class BasicObject :
    registerProperty(TransformProp)
{
    public:
        virtual ~BasicObject() = default;

        // Children are borrowed, not owned. The engine only reads these lists.
        std::vector<BasicObject*> const_children = {};
        std::vector<BasicObject*> dynamic_children = {};
};

#endif
