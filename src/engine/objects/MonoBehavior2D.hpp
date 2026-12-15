#ifndef OBJECT_MONOBEHAVIOR2D_HPP
#define OBJECT_MONOBEHAVIOR2D_HPP

#include <cassert>

class BasicObject2D;
class Engine;

// 2D counterpart of MonoBehavior. The owner is a BasicObject2D, while the
// callback lifetime and engine binding rules are identical.
class MonoBehavior2D {
    public:
        virtual ~MonoBehavior2D() = default;

        // Called once before onStart, after all behaviors are attached to the engine.
        virtual void onInit(){
        }

        void setOwner(BasicObject2D* owner){
            owner_ = owner;
        }

        BasicObject2D* owner() const{
            return owner_;
        }

        void setEngine(Engine& engine){
            engine_ = &engine;
        }

        void clearEngine(){
            engine_ = nullptr;
        }

        Engine& engine() const{
            assert(engine_ != nullptr);
            return *engine_;
        }

        virtual void onStart(){
        }

        virtual void onUpdate(double deltaSeconds){
            (void)deltaSeconds;
        }

        virtual void onReversedUpdate(double deltaSeconds){
            (void)deltaSeconds;
        }

        virtual void onRender(){
        }

        virtual void onReversedRender(){
        }

        virtual void onDestroy(){
        }

    private:
        BasicObject2D* owner_ = nullptr;
        Engine* engine_ = nullptr;
};

#endif
