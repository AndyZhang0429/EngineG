# MonoBehavior

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/engine/objects/MonoBehavior.md)
> Source: [MonoBehavior.hpp](../../../../../../../src/engine/objects/MonoBehavior.hpp)
> File: [MonoBehavior.hpp](MonoBehavior.hpp.md)

## Overview

Base class for hand-written 3D behavior scripts, mixed into generated object classes via property composition.

## Code comments

```cpp
// Base class for hand-written behavior scripts. A behavior is mixed into a
// generated object through registerProperty(<Script>); MonoBehavior itself is
// inherited non-virtually so every script owns an independent base subobject.

        // Called once before onStart, after all behaviors are attached to the engine.

        // Valid during onStart/onUpdate/onRender/onDestroy. Engine guarantees
        // that the behavior is attached for the whole callback lifetime.

        // Post-order counterpart: runs after all descendant onUpdate calls.

        // Post-order counterpart: runs after all descendant onRender calls.
```

## Examples

```cpp
// Unity-style component: builds a short back-and-forth rotation clip for one
// arm bone when the model has no authored clips, then hands it to AnimatorProp.
class ArmSwingBehavior : public MonoBehavior {
    public:
        // Inspector-style fields.
        std::string boneName = "左腕";
        std::string clipName = "ArmSwing";
        Vec3 axis = {0.0, 0.0, 1.0};
        double angleDegrees = 60.0;
        double duration = 2.0;
        bool onlyWhenNoClip = true;

        void onInit() override;
};
```

Source: [src/test/scripts/ArmSwingBehavior.hpp](../../../../../../../src/test/scripts/ArmSwingBehavior.hpp)
