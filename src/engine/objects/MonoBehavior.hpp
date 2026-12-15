#ifndef OBJECT_MONOBEHAVIOR_HPP
#define OBJECT_MONOBEHAVIOR_HPP

#include <cassert>

class BasicObject;
class Engine;

// Base class for hand-written behavior scripts. A behavior is mixed into a
// generated object through registerProperty(<Script>); MonoBehavior itself is
// inherited non-virtually so every script owns an independent base subobject.
class MonoBehavior {
    public:
        virtual ~MonoBehavior() = default;

        // Called once before onStart, after all behaviors are attached to the engine.
        virtual void onInit(){
        }

        void setOwner(BasicObject* owner){
            owner_ = owner;
        }

        BasicObject* owner() const{
            return owner_;
        }

        void setEngine(Engine& engine){
            engine_ = &engine;
        }

        void clearEngine(){
            engine_ = nullptr;
        }

        // Valid during onStart/onUpdate/onRender/onDestroy. Engine guarantees
        // that the behavior is attached for the whole callback lifetime.
        Engine& engine() const{
            assert(engine_ != nullptr);
            return *engine_;
        }

        virtual void onStart(){
        }

        virtual void onUpdate(double deltaSeconds){
            (void)deltaSeconds;
        }

        // Post-order counterpart: runs after all descendant onUpdate calls.
        virtual void onReversedUpdate(double deltaSeconds){
            (void)deltaSeconds;
        }

        virtual void onRender(){
        }

        // Post-order counterpart: runs after all descendant onRender calls.
        virtual void onReversedRender(){
        }

        virtual void onDestroy(){
        }

    private:
        BasicObject* owner_ = nullptr;
        Engine* engine_ = nullptr;
};

#endif
