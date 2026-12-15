#include "PanelInitScript.hpp"

#include <engine/objects/BasicObject2D.hpp>
#include <engine/objects/properties/Rect2D.hpp>

void PanelInitScript::onInit(){
    if(owner() == nullptr){
        return;
    }

    owner()->transform2D.position = {0.62, 0.10, 1.0};
    owner()->transform2D.width = 0.28;
    owner()->transform2D.height = 0.28;

    if(Rect2DProp* rectProp = dynamic_cast<Rect2DProp*>(owner())){
        rectProp->color = {0.95, 0.55, 0.15, 0.85};
    }
}
