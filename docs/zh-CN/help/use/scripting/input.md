# 鼠标与键盘输入

> 语言：简体中文 · [English (United States)](../../../../en-US/help/use/scripting/input.md)
> 更新：2026-12-30
> 所属手册：[编辑器用户手册](../editor-manual.md)
> 相关文档：[脚本编写指南](scripting.md) · [脚本面板](scripts-panel.md)

行为脚本通过 `engine()` 查询当前窗口的键盘和鼠标输入。输入只在生成的运行时中更新；编辑器场景、2D 布局和停止状态的游戏预览中的按键与鼠标操作不会进入脚本。编辑器自身的快捷键和鼠标手势见[快捷键与输入摘要](../reference/shortcuts.md)。

## 查询接口

以下接口可在 `onStart` 及之后的回调中使用。`onInit` 阶段不应依赖窗口或输入。

| 接口 | 含义 |
| --- | --- |
| `bool isKeyDown(Engine::Key key)` | 查询时该键是否处于按下状态。按住按键期间会持续返回 `true`，直到松开。 |
| `bool isKeyPressed(Engine::Key key)` | 该键是否在当前逻辑步首次按下。只在首次按下时的一步内返回 `true`；操作系统产生的按住连发不会再次触发。 |
| `bool isMouseButtonDown(Engine::MouseButton button)` | 查询时该鼠标按键是否处于按下状态。 |
| `bool isMouseButtonPressed(Engine::MouseButton button)` | 该鼠标按键是否在当前逻辑步首次按下。 |
| `const MouseState& mouseState()` | 返回当前鼠标位置、本步累计位移和滚轮增量。 |

`MouseState` 的字段：

| 字段 | 含义 |
| --- | --- |
| `x`、`y` | 光标在窗口内容区域中的位置，原点在左上角，`x` 向右、`y` 向下。 |
| `deltaX`、`deltaY` | 自上一个逻辑步以来累计的光标位移。 |
| `scrollX`、`scrollY` | 自上一个逻辑步以来累计的滚轮增量；`scrollY` 为正值表示向上滚动。 |

每次逻辑步结束时，按键和鼠标按键的“本步首次按下”状态以及 `deltaX`、`deltaY`、`scrollX`、`scrollY` 都会清零。鼠标位置 `x`、`y` 会保留到后续步骤。`isKeyDown` 和 `isMouseButtonDown` 则反映按键当前是否仍处于按住状态。窗口收到第一个光标位置事件时只记录位置，不会产生位移增量。

## 键盘键名

`Engine::Key` 覆盖引擎窗口能够收到的 GLFW 键盘键名（`GLFW_KEY_UNKNOWN` 除外）。在 C++ 中使用作用域名称，例如 `Engine::Key::W`、`Engine::Key::Space`、`Engine::Key::LeftShift`。

| 类别 | 枚举值 |
| --- | --- |
| 字母键 | `A`–`Z` |
| 数字键行 | `Digit0`–`Digit9` |
| 功能键 | `F1`–`F25` |
| 空格与标点 | `Space`、`Apostrophe`、`Comma`、`Minus`、`Period`、`Slash`、`Semicolon`、`Equal`、`LeftBracket`、`Backslash`、`RightBracket`、`GraveAccent`、`World1`、`World2` |
| 编辑与导航 | `Escape`、`Enter`、`Tab`、`Backspace`、`Insert`、`Delete`、`Left`、`Right`、`Up`、`Down`、`PageUp`、`PageDown`、`Home`、`End` |
| 锁定与系统键 | `CapsLock`、`ScrollLock`、`NumLock`、`PrintScreen`、`Pause`、`Menu` |
| 小键盘 | `Keypad0`–`Keypad9`、`KeypadDecimal`、`KeypadDivide`、`KeypadMultiply`、`KeypadSubtract`、`KeypadAdd`、`KeypadEnter`、`KeypadEqual` |
| 修饰键 | `LeftShift`、`RightShift`、`LeftControl`、`RightControl`、`LeftAlt`、`RightAlt`、`LeftSuper`、`RightSuper` |

修饰键按左右区分，并作为独立按键查询；接口不提供组合键字符串或字符文本，例如按下 `Shift` 和数字键时，可以分别查询 `LeftShift` 和 `Digit1`。

## 鼠标按键

`Engine::MouseButton` 支持：

- `Engine::MouseButton::Left`
- `Engine::MouseButton::Middle`
- `Engine::MouseButton::Right`

鼠标位置 `x`、`y` 是窗口内容区域坐标，不会自动转换为场景视图、游戏视图、2D 画布或世界坐标；脚本需要根据自己关心的视口进行换算。

## 示例：控制旋转

下面的 `Controllable` 是 3D 行为脚本：按住 `A`/`D` 或按住鼠标右键左右移动来绕 Y 轴旋转，按空格把物体移回原点。

`Scripts/Controllable.hpp`：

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

`Scripts/Controllable.cpp`：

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

`onUpdate` 的 `deltaSeconds` 用于让按键旋转速度不依赖帧率；`isKeyPressed` 只触发一次；`deltaX` 是本逻辑步内累计的鼠标水平位移。

## 限制与注意事项

- 输入只在生成的运行时中更新；编辑器中的场景视图和面板操作不会驱动脚本。
- 没有文本输入、按键连发回调、输入重绑定或输入动作映射接口；需要“组合键”或“按下一次执行动作”时，由脚本自行组合按键查询。
- 一个逻辑步内可能收到多个光标位置和滚轮事件，位移与滚轮增量会累加；逻辑步结束后清零。
- 不要从其他线程查询或修改输入状态。

## 相关文档

- [脚本编写指南](scripting.md)
- [脚本面板](scripts-panel.md)
- [预制体与 dynamic_children](prefab.md)
- [快捷键与输入摘要](../reference/shortcuts.md)
- [Engine 代码文档](../../develop/src/engine/Engine.md)
