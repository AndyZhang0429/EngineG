# MonoBehavior

> 语言：简体中文 · [English (United States)](../../../../../../en-US/help/develop/src/engine/objects/MonoBehavior.md)
> 源码：[MonoBehavior.hpp](../../../../../../../src/engine/objects/MonoBehavior.hpp)
> 文件：[MonoBehavior.hpp](MonoBehavior.hpp.md)

## 概述

手写 3D 行为脚本基类，通过属性混入生成的对象类并提供引擎回调。

## 代码注释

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

## 用例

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

来源：[src/test/scripts/ArmSwingBehavior.hpp](../../../../../../../src/test/scripts/ArmSwingBehavior.hpp)
