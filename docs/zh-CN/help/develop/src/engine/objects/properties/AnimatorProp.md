# AnimatorProp

> 语言：简体中文 · [English (United States)](../../../../../../../en-US/help/develop/src/engine/objects/properties/AnimatorProp.md)
> 源码：[AnimatorProp.hpp](../../../../../../../../src/engine/objects/properties/AnimatorProp.hpp) · [AnimatorProp.cpp](../../../../../../../../src/engine/objects/properties/AnimatorProp.cpp)
> 文件：[AnimatorProp.hpp / AnimatorProp.cpp](AnimatorProp.hpp.md)

## 概述

蒙皮网格的播放控制器；引擎在所属物体行为执行后推进它，脚本通过公开字段与播放方法控制播放。

## 代码注释

```cpp
// Playback controller for a skinned mesh. The engine advances it once per
// logic step after the owning object's behaviors have run. Scripts control
// playback through the public fields and transport methods; they never sample
// clips or build skinning matrices themselves.

        // Authored controls.

        // Runtime state (read-only for scripts).

        // Transport commands are consumed by the next animation step.
```
