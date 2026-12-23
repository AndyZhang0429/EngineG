# EngineRenderContext

> 语言：简体中文 · [English (United States)](../../../../../en-US/help/develop/src/engine/EngineRenderContext.md)
> 源码：[Engine.hpp](../../../../../../src/engine/Engine.hpp) · [Engine.cpp](../../../../../../src/engine/Engine.cpp)
> 文件：[Engine.hpp / Engine.cpp](Engine.hpp.md)

## 概述

编辑器用于在引擎渲染通道中挂接 ImGui 覆盖层的公开句柄集合。

## 代码注释

```cpp
// Public rendering seam used by the editor to host an ImGui overlay without
// reaching into Engine internals. The handles stay valid for the lifetime of
// the Engine; the UI render pass is the pass that receives the final 2D/UI
// layer and the editor overlay.
```
