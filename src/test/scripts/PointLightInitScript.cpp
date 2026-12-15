#include "PointLightInitScript.hpp"

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Light.hpp>

void PointLightInitScript::onInit(){
    if(owner() == nullptr){
        return;
    }

    LightProp* lightProp = dynamic_cast<LightProp*>(owner());

    if(lightProp == nullptr){
        return;
    }

    lightProp->light.type = LightType::Point;
    lightProp->light.color = {1.0, 0.82, 0.68};
    lightProp->light.intensity = 4.0;
    lightProp->light.range = 20.0;
    owner()->transform.translate = {2.2, 3.2, -2.6};
}
