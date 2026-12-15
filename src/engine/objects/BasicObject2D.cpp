#include "BasicObject2D.hpp"

#include <stdexcept>

void BasicObject2D::onUpdate(double deltaSeconds){
    for(MonoBehavior2D* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->onUpdate(deltaSeconds);
        }
    }
}

void BasicObject2D::onReversedUpdate(double deltaSeconds){
    for(MonoBehavior2D* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->onReversedUpdate(deltaSeconds);
        }
    }
}

void BasicObject2D::onRender(){
    for(MonoBehavior2D* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->onRender();
        }
    }
}

void BasicObject2D::onReversedRender(){
    for(MonoBehavior2D* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->onReversedRender();
        }
    }
}

void BasicObject2D::initBehaviors(){
    if(behaviorsInitialized_){
        return;
    }

    for(MonoBehavior2D* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->onInit();
        }
    }

    behaviorsInitialized_ = true;
}

void BasicObject2D::attachEngine(Engine& engine){
    for(MonoBehavior2D* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->setEngine(engine);
        }
    }
}

void BasicObject2D::detachEngine(){
    for(MonoBehavior2D* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->clearEngine();
        }
    }
}

void BasicObject2D::startBehaviors(){
    if(behaviorsStarted_){
        return;
    }

    for(MonoBehavior2D* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->onStart();
        }
    }

    behaviorsStarted_ = true;
}

void BasicObject2D::destroyBehaviors(){
    if(!behaviorsStarted_ || behaviorsDestroyed_){
        return;
    }

    for(MonoBehavior2D* behavior : behaviors_){
        if(behavior != nullptr){
            behavior->onDestroy();
        }
    }

    behaviorsDestroyed_ = true;
}

void BasicObject2D::registerBehavior(MonoBehavior2D* behavior){
    if(behavior == nullptr){
        throw std::invalid_argument("BasicObject2D::registerBehavior: behavior must not be null");
    }

    behaviors_.push_back(behavior);
}
