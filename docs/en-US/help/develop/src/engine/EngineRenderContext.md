# EngineRenderContext

> Language: English (United States) · [简体中文](../../../../../zh-CN/help/develop/src/engine/EngineRenderContext.md)
> Source: [Engine.hpp](../../../../../../src/engine/Engine.hpp) · [Engine.cpp](../../../../../../src/engine/Engine.cpp)
> File: [Engine.hpp / Engine.cpp](Engine.hpp.md)

## Overview

Public rendering handles the editor uses to host an ImGui overlay inside the engine's UI render pass.

## Code comments

```cpp
// Public rendering seam used by the editor to host an ImGui overlay without
// reaching into Engine internals. The handles stay valid for the lifetime of
// the Engine; the UI render pass is the pass that receives the final 2D/UI
// layer and the editor overlay.
```
