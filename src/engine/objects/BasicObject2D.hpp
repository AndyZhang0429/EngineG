#ifndef OBJECT_BASICOBJECT2D_HPP
#define OBJECT_BASICOBJECT2D_HPP

#include "MonoBehavior2D.hpp"
#include "Property.hpp"
#include "properties/Transform2D.hpp"

#include <vector>

class Engine;

// 2D object base. Its hierarchy, behavior lifecycle and engine callbacks
// mirror BasicObject, while the transform is Transform2D.
class BasicObject2D :
    registerProperty(Transform2DProp)
{
    public:
        BasicObject2D() = default;
        virtual ~BasicObject2D() = default;

        BasicObject2D(const BasicObject2D&) = delete;
        BasicObject2D& operator=(const BasicObject2D&) = delete;
        BasicObject2D(BasicObject2D&&) = delete;
        BasicObject2D& operator=(BasicObject2D&&) = delete;

        virtual void onUpdate(double deltaSeconds);
        virtual void onReversedUpdate(double deltaSeconds);
        virtual void onRender();
        virtual void onReversedRender();

        void attachEngine(Engine& engine);
        void detachEngine();

        void initBehaviors();
        void startBehaviors();
        void destroyBehaviors();

        template <class T>
        T* getBehavior(){
            for(MonoBehavior2D* behavior : behaviors_){
                if(T* typed = dynamic_cast<T*>(behavior)){
                    return typed;
                }
            }

            return nullptr;
        }

        std::vector<BasicObject2D*> const_children = {};
        std::vector<BasicObject2D*> dynamic_children = {};

        // Built-in hidden flag. Hidden objects and their subtrees are skipped
        // by engine updates and rendering; it cannot be removed like props.
        bool hidden = false;

    protected:
        void registerBehavior(MonoBehavior2D* behavior);

    private:
        std::vector<MonoBehavior2D*> behaviors_;
        bool behaviorsInitialized_ = false;
        bool behaviorsStarted_ = false;
        bool behaviorsDestroyed_ = false;
};

#endif
