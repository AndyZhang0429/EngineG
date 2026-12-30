# 脚本面板

> 语言：简体中文 · [English (United States)](../../../../en-US/help/use/scripting/scripts-panel.md)
> 更新：2026-12-25
> 所属手册：[编辑器用户手册](../editor-manual.md)

“脚本”面板管理行为脚本源文件。

## 创建脚本

输入**类名**，选择 **3D** 或 **2D**，然后点击**创建**。编辑器会创建两个文件：

- `Scripts/<Name>.hpp`
- `Scripts/<Name>.cpp`

3D 脚本的头文件派生自 `MonoBehavior`，2D 脚本的头文件派生自 `MonoBehavior2D`；两者都包含一个 `onUpdate(double deltaSeconds)` 存根。类名必须是合法的 C++ 标识符，不能是保留名称，并且在脚本和物体类中必须唯一。

下方列表显示每个脚本所属的世界和状态。缺少 `.cpp` 的脚本会带有相应标记。**删除**按钮会删除脚本并要求确认；如果脚本已被附加，其引用也会一并移除。脚本删除无法撤销。

## 附加脚本

可以通过以下任一位置将兼容的脚本附加到选中的物体：

- “脚本”面板中的**附加到选中对象**；
- 检视器行为脚本区域中的**附加脚本...**。

同一脚本可以附加到多个物体；上述两个入口都支持继续附加已使用的脚本。每个物体持有独立的行为实例。“脚本”面板还会显示每个脚本被多少个物体使用。

## 示例 — 创建并运行 Bob 脚本

此示例创建一个让所属物体上下移动的 3D 行为脚本。它假设已按快速开始创建带有 3D 网格的项目；如果跳过了网格步骤，可以将脚本附加到任意 3D 物体上。运动只会在点击**开始**后启动的生成运行时中可见，在停止状态的游戏预览或场景视图中都看不到。

1. 按 `Ctrl+5` 聚焦“脚本”面板。
2. 输入 `Bob` 作为**类名**，选择 **3D**，然后点击**创建**。编辑器会创建 `Scripts/Bob.hpp` 和 `Scripts/Bob.cpp`。
3. 在文本编辑器中打开 `Scripts/Bob.hpp`，添加下面所示的 `private` 成员。完整文件应为：

   ```cpp
   #pragma once

   #include <engine/objects/MonoBehavior.hpp>

   class Bob : public MonoBehavior {
   public:
       void onUpdate(double deltaSeconds) override;

   private:
       double elapsed_ = 0.0;
   };
   ```

4. 将 `Scripts/Bob.cpp` 的内容替换为：

   ```cpp
   #include "Bob.hpp"

   #include <engine/objects/BasicObject.hpp>

   #include <cmath>

   void Bob::onUpdate(double deltaSeconds){
       auto* transform = dynamic_cast<TransformProp*>(owner());
       if(transform == nullptr){
           return;
       }

       elapsed_ += deltaSeconds;
       transform->transform.translate.y +=
           std::sin(elapsed_ * 2.0) * deltaSeconds;
   }
   ```

5. 在“对象”面板中选中 `Ninja`。在检视器的**行为脚本**区域中点击**附加脚本...**并选择 `Bob`。也可以使用“脚本”面板中的 Bob 行，点击**附加到选中对象**。
6. 保存并点击**开始**。网格应在其起始高度与比起始高度约高一个单位的位置之间上下振荡；点击**停止**结束运行。

头文件包含 `MonoBehavior`；源文件包含 `BasicObject.hpp`，以便使用 `TransformProp`。`owner()` 返回拥有该行为脚本的物体，`TransformProp::transform.translate` 是其 3D 位置。`elapsed_` 成员用于跨帧累计时间。

如果网格不在画面内，可使用[场景视图](../rendering/scene-view.md)为其取景，或调整相机。如果脚本无法附加，请确认它是 3D 脚本，并且 `Scripts/Bob.cpp` 存在。

更完整的脚本编写说明见[脚本编写指南](scripting.md)，其中介绍 `MonoBehavior` 生命周期和属性访问；用 `dynamic_children` 挂接运行时预制体见[预制体与 dynamic_children](prefab.md)，鼠标和键盘输入见[鼠标与键盘输入](input.md)。
