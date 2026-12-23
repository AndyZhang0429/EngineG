# AnimationRuntime

> Language: English (United States) · [简体中文](../../../../../../zh-CN/help/develop/src/engine/animation/AnimationRuntime.md)
> Source: [AnimationRuntime.hpp](../../../../../../../src/engine/animation/AnimationRuntime.hpp) · [AnimationRuntime.cpp](../../../../../../../src/engine/animation/AnimationRuntime.cpp)
> File: [AnimationRuntime.hpp / AnimationRuntime.cpp](AnimationRuntime.hpp.md)

## Overview

Engine runtime for AnimatorProp: lazily resolves clips by mesh revision, advances playback, and keeps the current skinning palette.

## Code comments

```cpp
// Engine-owned runtime for AnimatorProp. It resolves clips lazily against the
// mesh's current revision, advances playback, and keeps the latest skinning
// palette for rendering.

        // Advances one object if it carries an AnimatorProp.

        // Advances one animator against a specific mesh. Exposed for tests and
        // for the engine traversal.

        // Render-time lookup. Returns null unless the stored palette was built
        // for the same mesh and revision.

        // Rest pose palette (bind local TRS, no clip).

        // Forgets all per-animator runtime state. Used when the editor swaps
        // preview objects and invalidates their cached owner pointers.
```

## Examples

```cpp
void testRuntimeBasics(){
    Mesh mesh = makeChainMesh();
    AnimationRuntime runtime;

    const std::vector<glm::mat4> rest = AnimationRuntime::restPalette(*mesh.skeleton);
    CHECK(rest.size() == 2);
    CHECK(approxMat4(rest[0], glm::mat4(1.0f)));
    CHECK(approxMat4(rest[1], glm::mat4(1.0f)));

    AnimatorProp animator;
    animator.clip = "Rotate";
    animator.speed = 0.5f;
    animator.loop = true;
    animator.autoplay = true;

    CHECK(runtime.findPalette(&animator, &mesh, 0) == nullptr);
    runtime.step(animator, &mesh, 1.0);
    CHECK(animator.playing());
    CHECK(!animator.finished());
    CHECK(approx(animator.time(), 0.5));
    CHECK(approx(animator.duration(), 2.0));

    const std::vector<glm::mat4>* palette = runtime.findPalette(&animator, &mesh, 0);
    CHECK(palette != nullptr && palette->size() == 2);

    if(palette != nullptr && palette->size() == 2){
        CHECK(approxMat4((*palette)[0], glm::mat4(1.0f)));
        CHECK(approxMat4((*palette)[1], expectedUpperPalette(30.0f)));
    }

    // A revision mismatch must not return the old palette.
    CHECK(runtime.findPalette(&animator, &mesh, 1) == nullptr);
```

Source: [src/test/animation_tests.cpp](../../../../../../../src/test/animation_tests.cpp)
