#include "ModelInitScript.hpp"

#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Mesh.hpp>

#include <cstdlib>

void ModelInitScript::onInit(){
    if(owner() == nullptr){
        return;
    }

    MeshProp* meshProp = dynamic_cast<MeshProp*>(owner());

    if(meshProp == nullptr){
        return;
    }

    meshProp->mesh.loadModel(
        std::getenv("ENGINEG_MODEL") != nullptr
            ? std::getenv("ENGINEG_MODEL")
            : "table_scene/table_scene.egm"
    );

    owner()->transform.translate = {0.0, 0.0, 0.0};
    owner()->transform.rotate = {0.0, 0.0, 0.0, 1.0};
    owner()->transform.scale = {1.0, 1.0, 1.0};
    meshProp->mesh.color = {1.0, 1.0, 1.0};
}
