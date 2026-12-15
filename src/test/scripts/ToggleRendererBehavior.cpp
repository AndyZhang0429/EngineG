#include "ToggleRendererBehavior.hpp"

#include <engine/Engine.hpp>
#include <engine/objects/BasicObject.hpp>
#include <engine/objects/properties/Camera.hpp>

#include <cstdio>

namespace {

Camera* findCamera(BasicObject* object){
    if(object == nullptr){
        return nullptr;
    }

    if(CameraProp* cameraProp = dynamic_cast<CameraProp*>(object)){
        return &cameraProp->camera;
    }

    for(BasicObject* child : object->const_children){
        if(Camera* found = findCamera(child)){
            return found;
        }
    }

    for(BasicObject* child : object->dynamic_children){
        if(Camera* found = findCamera(child)){
            return found;
        }
    }

    return nullptr;
}

} // namespace

void ToggleRendererBehavior::onUpdate(double deltaSeconds){
    (void)deltaSeconds;

    if(owner() == nullptr){
        return;
    }

    if(!engine().isKeyPressed(Engine::Key::Enter)){
        return;
    }

    Camera* camera = findCamera(owner());

    if(camera == nullptr){
        return;
    }

    camera->rayTracing = !camera->rayTracing;
    std::fprintf(
        stderr,
        "[behavior] camera renderer: %s\n",
        camera->rayTracing ? "ray tracing" : "raster"
    );
}
