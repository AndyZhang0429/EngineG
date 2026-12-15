#include "RootInitScript.hpp"

#include <engine/objects/BasicObject.hpp>

void RootInitScript::onInit(){
    if(owner() == nullptr){
        return;
    }

    owner()->transform.translate = {0.0, 0.0, 0.0};
    owner()->transform.rotate = {0.0, 0.0, 0.0, 1.0};
    owner()->transform.scale = {1.0, 1.0, 1.0};
}
