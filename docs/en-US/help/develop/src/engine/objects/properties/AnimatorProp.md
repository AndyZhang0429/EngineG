# AnimatorProp

> Language: English (United States) · [简体中文](../../../../../../../zh-CN/help/develop/src/engine/objects/properties/AnimatorProp.md)
> Source: [AnimatorProp.hpp](../../../../../../../../src/engine/objects/properties/AnimatorProp.hpp) · [AnimatorProp.cpp](../../../../../../../../src/engine/objects/properties/AnimatorProp.cpp)
> File: [AnimatorProp.hpp / AnimatorProp.cpp](AnimatorProp.hpp.md)

## Overview

Playback controller for a skinned mesh; the engine advances it after the owning object's behaviors run, and scripts control playback through its fields and transport methods.

## Code comments

```cpp
// Playback controller for a skinned mesh. The engine advances it once per
// logic step after the owning object's behaviors have run. Scripts control
// playback through the public fields and transport methods; they never sample
// clips or build skinning matrices themselves.

        // Authored controls.

        // Runtime state (read-only for scripts).

        // Transport commands are consumed by the next animation step.
```
