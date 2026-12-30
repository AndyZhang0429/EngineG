# Mouse and keyboard input

> Language: English (United States) · [简体中文](../../../../zh-CN/help/use/scripting/input.md)
> Updated: 2026-12-30
> Manual: [Editor User Manual](../editor-manual.md)
> Related: [Scripting Guide](scripting.md) · [Scripts panel](scripts-panel.md)

Behavior scripts query keyboard and mouse input for the current window through `engine()`. Input is updated only in the generated runtime; key presses and mouse actions in the editor's Scene view, 2D Layout, and stopped Game preview do not reach scripts. For the editor's own shortcuts and mouse gestures, see [Shortcuts and input summary](../reference/shortcuts.md).

## Query API

The interfaces below are available from `onStart` onward. Do not rely on the window or input during `onInit`.

| Interface | Meaning |
| --- | --- |
| `bool isKeyDown(Engine::Key key)` | Whether the key is held at the time of the query. Remains `true` while the key is held, until it is released. |
| `bool isKeyPressed(Engine::Key key)` | Whether the key was first pressed during the current logic step. Returns `true` only for the step of the initial press; operating-system key repeat does not trigger it again. |
| `bool isMouseButtonDown(Engine::MouseButton button)` | Whether the mouse button is held at the time of the query. |
| `bool isMouseButtonPressed(Engine::MouseButton button)` | Whether the mouse button was first pressed during the current logic step. |
| `const MouseState& mouseState()` | Current mouse position, movement accumulated during the step, and wheel delta. |

`MouseState` fields:

| Field | Meaning |
| --- | --- |
| `x`, `y` | Cursor position in the window content area, with the origin at the top-left; `x` increases to the right and `y` increases downward. |
| `deltaX`, `deltaY` | Cursor movement accumulated since the previous logic step. |
| `scrollX`, `scrollY` | Wheel delta accumulated since the previous logic step; a positive `scrollY` means scrolling up. |

At the end of each logic step, the "pressed during this step" flags for keys and mouse buttons and `deltaX`, `deltaY`, `scrollX`, and `scrollY` are cleared. The mouse position `x`, `y` persists into later steps. `isKeyDown` and `isMouseButtonDown` continue to reflect whether a key or button is still held. The first cursor-position event records the position without producing a movement delta.

## Keyboard key names

`Engine::Key` covers the GLFW keyboard key names that the engine window can receive (except `GLFW_KEY_UNKNOWN`). Use scoped names in C++, for example `Engine::Key::W`, `Engine::Key::Space`, and `Engine::Key::LeftShift`.

| Category | Enumerators |
| --- | --- |
| Letters | `A`–`Z` |
| Number row | `Digit0`–`Digit9` |
| Function keys | `F1`–`F25` |
| Space and punctuation | `Space`, `Apostrophe`, `Comma`, `Minus`, `Period`, `Slash`, `Semicolon`, `Equal`, `LeftBracket`, `Backslash`, `RightBracket`, `GraveAccent`, `World1`, `World2` |
| Editing and navigation | `Escape`, `Enter`, `Tab`, `Backspace`, `Insert`, `Delete`, `Left`, `Right`, `Up`, `Down`, `PageUp`, `PageDown`, `Home`, `End` |
| Lock and system keys | `CapsLock`, `ScrollLock`, `NumLock`, `PrintScreen`, `Pause`, `Menu` |
| Keypad | `Keypad0`–`Keypad9`, `KeypadDecimal`, `KeypadDivide`, `KeypadMultiply`, `KeypadSubtract`, `KeypadAdd`, `KeypadEnter`, `KeypadEqual` |
| Modifiers | `LeftShift`, `RightShift`, `LeftControl`, `RightControl`, `LeftAlt`, `RightAlt`, `LeftSuper`, `RightSuper` |

Modifiers are distinguished by left/right side and queried as individual keys. The API does not provide shortcut strings or text characters; for example, when `Shift` and a digit key are pressed, you can query `LeftShift` and `Digit1` separately.

## Mouse buttons

`Engine::MouseButton` supports:

- `Engine::MouseButton::Left`
- `Engine::MouseButton::Middle`
- `Engine::MouseButton::Right`

Mouse positions `x` and `y` are window content-area coordinates. They are not automatically converted to Scene view, Game view, 2D canvas, or world coordinates; scripts perform any viewport conversion they need.

## Example: rotation control

The following `Controllable` is a 3D behavior: hold `A`/`D`, or hold the right mouse button and move horizontally, to rotate around the Y axis; press Space to move the object back to the origin.

`Scripts/Controllable.hpp`:

```cpp
#pragma once

#include <engine/objects/MonoBehavior.hpp>

class Controllable : public MonoBehavior {
public:
    void onUpdate(double deltaSeconds) override;

private:
    double yaw_ = 0.0;
};
```

`Scripts/Controllable.cpp`:

```cpp
#include "Controllable.hpp"

#include <engine/Engine.hpp>
#include <engine/objects/BasicObject.hpp>

#include <cmath>

void Controllable::onUpdate(double deltaSeconds){
    auto* object = owner();
    if(object == nullptr){
        return;
    }

    if(engine().isKeyDown(Engine::Key::A)){
        yaw_ -= 1.5 * deltaSeconds;
    }
    if(engine().isKeyDown(Engine::Key::D)){
        yaw_ += 1.5 * deltaSeconds;
    }
    if(engine().isMouseButtonDown(Engine::MouseButton::Right)){
        yaw_ += engine().mouseState().deltaX * 0.005;
    }
    if(engine().isKeyPressed(Engine::Key::Space)){
        object->transform.translate = {0.0, 0.0, 0.0};
    }

    object->transform.rotate = {
        0.0,
        std::sin(yaw_ * 0.5),
        0.0,
        std::cos(yaw_ * 0.5)
    };
}
```

`onUpdate`'s `deltaSeconds` keeps key rotation independent of frame rate; `isKeyPressed` fires only once; `deltaX` is the horizontal mouse movement accumulated during this logic step.

## Limitations and notes

- Input is updated only in the generated runtime; Scene view and panel operations in the editor do not drive scripts.
- There is no text input, key-repeat callback, input rebinding, or input action mapping; scripts combine key queries themselves for chords or one-shot actions.
- A logic step can receive multiple cursor-position and wheel events; movement and wheel deltas accumulate and are cleared after the step.
- Do not query or modify input state from other threads.

## Related documentation

- [Scripting Guide](scripting.md)
- [Scripts panel](scripts-panel.md)
- [Prefabs and dynamic_children](prefab.md)
- [Shortcuts and input summary](../reference/shortcuts.md)
- [Engine code documentation](../../develop/src/engine/Engine.md)
