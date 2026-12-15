#include "CanvasInitScript.hpp"

#include <engine/objects/BasicObject2D.hpp>

void CanvasInitScript::onInit(){
    if(owner() == nullptr){
        return;
    }

    owner()->transform2D.position = {0.05, 0.05, 0.0};
    owner()->transform2D.width = 0.50;
    owner()->transform2D.height = 0.50;
}
