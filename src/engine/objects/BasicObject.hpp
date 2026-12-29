#ifndef OBJECT_BASICOBJECT_HPP
#define OBJECT_BASICOBJECT_HPP

#include "MonoBehavior.hpp"
#include "Property.hpp"
#include "properties/Transform.hpp"

#include <cstdint>
#include <vector>

class Engine;

class BasicObject :
    registerProperty(TransformProp)
{
    public:
        BasicObject() = default;
        virtual ~BasicObject() = default;

        BasicObject(const BasicObject&) = delete;
        BasicObject& operator=(const BasicObject&) = delete;
        BasicObject(BasicObject&&) = delete;
        BasicObject& operator=(BasicObject&&) = delete;

        // Aggregate all mounted behaviors in registration order.
        virtual void onUpdate(double deltaSeconds);
        virtual void onReversedUpdate(double deltaSeconds);
        virtual void onRender();
        virtual void onReversedRender();

        void attachEngine(Engine& engine);
        void detachEngine();

        // Idempotent lifecycle entry points. Engine starts behaviors before the
        // first frame and destroys them while the engine is still alive.
        void initBehaviors();
        void startBehaviors();
        void destroyBehaviors();

        template <class T>
        T* getBehavior(){
            for(MonoBehavior* behavior : behaviors_){
                if(T* typed = dynamic_cast<T*>(behavior)){
                    return typed;
                }
            }

            return nullptr;
        }

        // Children are borrowed, not owned. The engine only reads these lists.
        std::vector<BasicObject*> const_children = {};
        std::vector<BasicObject*> dynamic_children = {};

        // Built-in hidden flag. Hidden objects and their subtrees are skipped
        // by engine updates and rendering; it cannot be removed like props.
        bool hidden = false;

    protected:
        void registerBehavior(MonoBehavior* behavior);

    private:
        std::vector<MonoBehavior*> behaviors_;
        bool behaviorsInitialized_ = false;
        bool behaviorsStarted_ = false;
        bool behaviorsDestroyed_ = false;
};

#endif
