#include "BasicObject.hpp"

#include <stdexcept>

void BasicObject::onUpdate(double deltaSeconds){
    for(MonoBehavior* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->onUpdate(deltaSeconds);
        }
    }
}

void BasicObject::onRender(){
    for(MonoBehavior* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->onRender();
        }
    }
}

void BasicObject::attachEngine(Engine& engine){
    for(MonoBehavior* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->setEngine(engine);
        }
    }
}

void BasicObject::detachEngine(){
    for(MonoBehavior* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->clearEngine();
        }
    }
}

void BasicObject::startBehaviors(){
    if(behaviorsStarted_){
        return;
    }

    for(MonoBehavior* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->onStart();
        }
    }

    behaviorsStarted_ = true;
}

void BasicObject::destroyBehaviors(){
    if(!behaviorsStarted_ || behaviorsDestroyed_){
        return;
    }

    for(MonoBehavior* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->onDestroy();
        }
    }

    behaviorsDestroyed_ = true;
}

void BasicObject::registerBehavior(MonoBehavior* behavior){
    if(behavior == nullptr){
        throw std::invalid_argument("BasicObject::registerBehavior: behavior must not be null");
    }

    behaviors_.push_back(behavior);
}
