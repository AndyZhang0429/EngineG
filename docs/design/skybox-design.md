# 天空盒与相机背景设计

> 状态：已实现（v1；实际实现与设计取舍见第 11 节）。
> 适用范围：CameraProperty、编辑器、代码生成、运行时渲染。
> 相关文档：[编辑器设计](editor-design.md)、[工程结构](project-structure.md)、[代码生成规格](codegen-spec.md)。

## 1. 摘要

每个相机有一个天空盒模式枚举和一个基础背景色：

- `skyboxMode` 从以下三个值中选择：
  - `solidColor`：不添加天空盒层；相机背景就是 `clearColor`。
  - `cubemap`：通过 JSON 定义加载六面贴图天空盒。
  - `shader`：自定义全屏天空盒 shader。
- `clearColor` 永远是基础背景色。六面贴图或 shader 天空盒以 alpha 合成方式叠加在 `clearColor` 之上。
- 相机记录天空盒 JSON 路径。JSON 位于 `Assets/Skyboxes/`，可用相对路径指向六面图片。
- 在 `shader` 模式下，向天空盒 shader 传入两个有符号 32 位整数：
  - `skyboxTime`：时间；单位由 shader 或使用方定义。
  - `skyboxVariant`：变种选择；含义由 shader 或使用方定义。
- `skyboxTime` 与 `skyboxVariant` 是 CameraProperty 的字段。引擎原样传给 shader，不定义单位，也不自动递增。
- 透明不是单独的模式，而是 `solidColor` 模式且 `clearColor.a == 0.0`。在 cubemap/shader 模式下，天空盒层的透明像素也会露出 `clearColor`；如果该颜色本身透明，则相机像素透明。
- 六面贴图缺图 = 无图片 = 该部分天空盒层透明，因此显示背景纯色。带 alpha 的图片与 `clearColor` 做 source-over 合成。

相机的默认值为：

```json
{
    "skyboxMode": "solidColor",
    "skybox": "",
    "skyboxTime": 0,
    "skyboxVariant": 0,
    "clearColor": [0.0, 0.0, 0.0, 0.0]
}
```

因此，相机未配置天空盒时默认输出透明背景，满足要求。

## 2. CameraProperty 数据模型

### 2.1 字段

在 `Objects/<id>.json` 的 camera 属性组件中增加以下可选字段：

| 字段 | 类型 | 默认值 | 含义 |
| --- | --- | --- | --- |
| `skyboxMode` | 枚举字符串 | `"solidColor"` | 选择天空盒层模式。 |
| `skybox` | 字符串 | `""` | 相对于 `Assets/Skyboxes/` 的 JSON 路径，供 `cubemap` 和 `shader` 使用。 |
| `skyboxTime` | 有符号 32 位整数 | `0` | 不解释的 shader 参数，仅 `shader` 模式使用。 |
| `skyboxVariant` | 有符号 32 位整数 | `0` | 不解释的 shader 参数，仅 `shader` 模式使用。 |
| `clearColor` | RGBA 数组 | `[0.0, 0.0, 0.0, 0.0]` | 所有模式共用的基础背景色。alpha 为 `0.0` 表示透明。 |

引擎侧 `Camera` 结构和编辑器侧 `CameraPropData` 镜像这些字段。
`SkyboxMode` 是枚举：

```cpp
enum class SkyboxMode {
    SolidColor,
    Cubemap,
    Shader
};
```

序列化为稳定、可读的字符串：

| 枚举 | JSON 值 | 下拉框显示 |
| --- | --- | --- |
| `SolidColor` | `"solidColor"` | Solid Color |
| `Cubemap` | `"cubemap"` | Cubemap |
| `Shader` | `"shader"` | Skybox Shader |

`clearColor` 是所有模式下相机目标的初始 clear 颜色。模式只决定在基础背景之上叠加哪种可选的天空盒层。

| 模式 | 天空盒层 | `clearColor` 的作用 | `skyboxTime` / `skyboxVariant` |
| --- | --- | --- | --- |
| `solidColor` | 无 | 最终背景 | 忽略 |
| `cubemap` | 六面贴图 | 底图与缺图回退 | 忽略 |
| `shader` | 自定义全屏 shader | 底图 | 传给 shader |

### 2.2 示例

```json
{
    "fov": 1.0471975511965976,
    "near": 0.1,
    "far": 1000.0,
    "rayTracing": false,
    "rayTracingSupersampling": 1,
    "skyboxMode": "cubemap",
    "skybox": "studio/studio.json",
    "skyboxTime": 1234,
    "skyboxVariant": 3,
    "clearColor": [0.04, 0.05, 0.08, 1.0]
}
```

即使当前模式不是 `shader`，`skyboxTime` 和 `skyboxVariant` 也会被保存，切换模式时不会丢失。它们在 `solidColor` 与 `cubemap` 模式下被忽略。

### 2.3 单位与运行期更新

- `skyboxTime` 和 `skyboxVariant` 是原始 `int32_t` 值。引擎不得缩放、截断、递增、解释或校验其单位。
- 渲染器在收集相机时读取当前 `CameraPropData` 值。行为脚本或应用可以在运行期修改这些值，下一帧会把新值传给天空盒 shader。
- 编辑器不会自动推进 `skyboxTime`。如果需要动画，由脚本（或其他运行时代码）使用自己的单位约定更新相机参数。
- 超出有符号 32 位范围的值属于工程数据解析错误。

## 3. 天空盒资源

### 3.1 文件夹与路径规则

创建标准工程目录：

```text
Assets/Skyboxes/
```

- 相机的 `skybox` 字段是相对 `Assets/Skyboxes/` 的路径，必须以 `.json` 结尾。
- 路径可以包含子目录。
- 绝对路径以及用 `..` 逃出 `Assets/Skyboxes/` 的路径会被拒绝。
- 天空盒 JSON 中的图片和 shader 路径相对于该 JSON 自身所在目录解析，引用文件同样必须位于 `Assets/Skyboxes/` 内。
- 新工程创建空的 `Assets/Skyboxes/` 目录。`Assets/Skyboxes/` 是必需目录，不能被 F2 重命名。
- F2 重命名时须同步更新：
  - JSON 文件或目录重命名后，相机上的 `skybox` 引用；
  - 图片或 SPV 文件重命名后，天空盒 JSON 内部的 faces 和 shader 路径。

JSON 格式由相机的 `skyboxMode` 选择。cubemap JSON 不能用于 `shader` 模式，反之亦然；校验会报告不匹配，渲染器回退到 `clearColor`。

### 3.2 Cubemap JSON

```json
{
    "format": "engineg.skybox.cubemap",
    "version": 1,
    "faces": {
        "positiveX": "studio/right.png",
        "negativeX": "studio/left.png",
        "positiveY": "studio/top.png",
        "negativeY": null,
        "positiveZ": "studio/front.png",
        "negativeZ": ""
    }
}
```

规则：

- `positiveX`、`negativeX`、`positiveY`、`negativeY`、`positiveZ`、`negativeZ` 对应六个世界轴方向。
- 面的值可以省略、为 `null`、或为 `""`，三者都表示**无图片**。
- 无图片的面在该方向上天空盒 alpha 为 `0.0`，是天空盒层的透明部分，因此会看到基础 `clearColor`。
- 六面可以任意组合有无图片。六面全部无图片时，天空盒层完全透明，相机背景等于 `clearColor`。
- 图片通过现有图片加载路径解码，按颜色数据使用（在需要时从 sRGB 解码到线性），可以带 alpha 通道。其 alpha 在叠加到 `clearColor` 时参与合成。
- 写出的路径无法读取属于校验/运行时警告，并按无图片处理。主动不填（无图片）不产生警告。
- 六面图片应为正方形，且所有存在图片的面尺寸一致。当前 v1 尚未校验尺寸；每个面按实际尺寸加载和采样。
- v1 实现使用下面的“从相机中心向外看”约定。图片上传时不翻转纵向坐标，`v = 0` 对应图片顶部；“右”和“上”是面对该面中心时图片在原点的方向：

  | 面 | 图片右方向 | 图片上方向 |
  | --- | --- | --- |
  | `positiveX` | `+Z` | `+Y` |
  | `negativeX` | `-Z` | `+Y` |
  | `positiveY` | `+X` | `+Z` |
  | `negativeY` | `+X` | `-Z` |
  | `positiveZ` | `-X` | `+Y` |
  | `negativeZ` | `+X` | `+Y` |

  与标准 OpenGL cubemap 图片约定相比，侧面图片可能需要水平镜像。v1 已用六个纯色面验证左右方向；上下方向按上表实现，仍建议用带标签的基准场景确认。

### 3.3 Shader JSON

```json
{
    "format": "engineg.skybox.shader",
    "version": 1,
    "vertex": "procedural_sky.vert.spv",
    "fragment": "procedural_sky.frag.spv"
}
```

规则：

- `fragment` 必填。`vertex` 可选；省略时使用引擎内置的全屏顶点阶段重建视线方向。
- SPIR-V 路径相对于该 JSON 解析。该 shader 使用专用天空盒管线布局与接口，不复用 mesh 或光追 shader 布局。
- shader 或其 SPV 缺失、不可读时为警告；渲染器回退为无天空盒层，只显示 `clearColor`。
- shader JSON 不包含 `skyboxTime` 或 `skyboxVariant`；这两个值来自 CameraProperty 并以 push constant 传入。
- 与其他 EngineG shader 一样，编辑器不编译 GLSL，外部提供 `.spv` 文件。

### 3.4 天空盒 shader 接口

天空盒渲染一个全屏三角形，输出直通 alpha 的 RGBA 层；引擎再将其与 `clearColor` 合成。shader 不应自行预乘 `clearColor`，合成由引擎完成。

固定的每相机值通过 **112 字节 push constant** 传入（不是 UBO，也不需要 descriptor set）。两个相机参数位于 `timeVariant`，v1 只定义 `x` 和 `y`：

```glsl
layout(push_constant) uniform SkyboxFrame {
    mat4 inverseViewProjection; // 裁剪空间 -> 世界方向
    vec4 cameraPosition;        // xyz = 相机世界坐标
    ivec4 timeVariant;          // x = skyboxTime, y = skyboxVariant, z/w = 0
    vec4 clearColor;            // 该相机的基础背景色
} skybox;

layout(location = 0) in vec3 vDirection; // 未归一化的世界空间视线向量
layout(location = 0) out vec4 outColor;  // 直通 RGBA，由引擎合成
```

- `skyboxTime` 和 `skyboxVariant` 通过 `timeVariant.x`、`timeVariant.y` 传入。它们是有符号 32 位值，单位和含义由 shader/应用定义。
- 内置顶点阶段在 location 0 输出未归一化的 `vDirection`，fragment 中应先 `normalize(vDirection)`。没有设置 `vertex` 时会使用该内置顶点阶段。
- 如果提供自定义顶点阶段，它必须用 `gl_VertexIndex` 生成全屏三角形，并在 location 0 输出同一坐标系下的未归一化世界方向。
- 自定义 fragment 必须声明相同的输入/输出。它可以使用 `vDirection` 做程序化天空，也可以忽略方向。
- `outColor.a` 作为天空盒层的 alpha 参与与 `clearColor` 的合成。`0.0` 表示露出背景色，`1.0` 表示覆盖背景。
- v1 只传两个 32 位整数。`timeVariant.z` 和 `timeVariant.w` 为未来的格式/版本扩展保留；增加参数必须修改接口/格式版本，不能隐式改变该 block。

一个最小的 fragment 示例：

```glsl
layout(push_constant) uniform SkyboxFrame {
    mat4 inverseViewProjection;
    vec4 cameraPosition;
    ivec4 timeVariant;
    vec4 clearColor;
} skybox;

layout(location = 0) in vec3 vDirection;
layout(location = 0) out vec4 outColor;

void main(){
    int variant = skybox.timeVariant.y;
    float phase = float(skybox.timeVariant.x) * 0.001;
    vec3 color = variant == 0
        ? vec3(0.10, 0.20, 0.45)
        : vec3(0.45, 0.15, 0.25);
    outColor = vec4(color * (0.8 + 0.2 * sin(phase)), 1.0);
}
```

注意：v1 自定义天空盒 shader 的 pipeline layout 不包含 descriptor set；不要声明额外 sampler/uniform binding。需要引用贴图时请使用 `cubemap` 模式。

内置 cubemap 和纯色模式不使用这个自定义 shader 接口。

## 4. 背景合成

### 4.1 分层模型

相机目标是一张直通 alpha 的 RGBA 图像：

1. 用 `clearColor`（RGBA）清空目标。
2. `solidColor` 模式：没有附加层，背景就是 `clearColor`。
3. `cubemap` 模式：把内置六面天空盒渲染到一个透明的 RGBA 层。无图片的面输出 alpha `0.0`。
4. `shader` 模式：使用上述接口把自定义天空盒渲染到一个透明 RGBA 层，`skyboxTime` 与 `skyboxVariant` 来自相机。
5. 用直通 alpha 的 source-over 把天空盒层合成到 `clearColor` 上。
6. 在得到的背景上渲染场景（光栅或光追）。

对于天空盒层 `S` 与基础色 `B`：

```text
outA = S.a + B.a * (1 - S.a)

outRGB = (S.rgb * S.a + B.rgb * B.a * (1 - S.a)) / outA
         （outA > 0 时；否则为 (0, 0, 0)）
```

结论：

- 无图片（`S.a == 0`）时，输出为背景色 `B`。
- 图片 alpha 小于 1 时，其颜色与 `B` 混合，结果 alpha 同时包含两者的 alpha。
- `B.a == 0` 时，在层透明处最终像素透明。
- `B.a == 1` 时，层透明处最终像素不透明。
- 因此透明背景由 `clearColor.a == 0.0` 表示（通常是 `solidColor` 模式）；没有单独的 `None` 模式。

实现中，`clearColor.a` 既不是 0 也不是 1 时不能直接使用普通固定管线的直通 alpha 混合，否则会出现暗边。image-tool 路径会把天空盒层渲染到临时直通 alpha 纹理，再由 `skybox_composite` shader 按上面的公式合成到相机目标，因而 0、1 和中间值都保持正确结果。直接/光追路径最终叠加到不透明的窗口背景上，固定管线的直通 alpha 混合结果等价于先合成到不透明底色；该路径不暴露相机图像 alpha。

### 4.2 相机目标与渲染路径

为了实现以下语义，每个相机都需要自己的 RGBA 颜色目标：

- 每相机的 `clearColor`；
- 每相机的 cubemap/shader 天空盒与模式；
- 相机图像中的 alpha。

v1 的 image-tool 图路径为每台相机建立独立的 RGBA 目标（以及一个临时天空盒层目标）：

- 光栅相机：清为 `clearColor`，渲染天空盒层，用 shader 合成背景，再渲染场景。
- 光追相机：在同一个 image-tool 路径中仍按光栅相机处理（沿用原有 image-tool 限制）。非 image-tool 路径下，内置 `rt.comp` 在主射线未命中时采样相机天空盒、按 source-over 与 `clearColor` 合成并写入背景 alpha；主射线命中、次级反射/折射和透明界面的环境采样也返回天空盒颜色。内置 RT 相机不再依赖引擎预绘背景层；自定义 RT shader 仍保留该背景层。
- 未绑定 Canvas 的相机使用视口尺寸的目标。
- 最终 Canvas 显示使用直通 alpha 混合叠加在窗口背景上；窗口背景默认为 `(0, 0, 0, 1)`。

非 image-tool 的直接路径没有为每台相机保存对外图像。光栅相机逐相机在 swapchain 上画 `clearColor` 基底、天空盒层和场景；自定义 RT shader 使用相同的预绘背景层；内置 RT shader 自己输出天空盒与 `clearColor` 合成的背景。这样每台相机有独立的 `clearColor`/天空盒模式，视觉上透明像素露出窗口背景；但该路径不保留相机图像 alpha，只有 image-tool 路径能把透明相机图像交给后续工具和 Canvas。

`clearColor` 的 alpha 不表示操作系统级游戏窗口透明。最终显示窗口仍有引擎/播放器背景；相机图像 alpha 是 image tools、Canvas 和合成器使用的值。桌面透明窗口需要另立设计。

### 4.3 光追兼容性

- 可见背景：光栅相机通过背景 pass 绘制天空盒；光追相机由内置 `rt.comp` 在主射线未命中时自己采样同一相机天空盒，与 `clearColor` 做 source-over 后写入最终背景 alpha。自定义 RT shader 仍使用引擎预绘的光栅背景层。
- 环境：内置 `rt.comp` 对所有 miss（主射线、次级反射/折射、透明界面反射）采样相机天空盒。主射线未命中会把天空盒与 `clearColor` 合成并输出合成后的 alpha；次级 miss 使用天空盒 RGB，即使采样像素 alpha 为 `0` 也照常返回其 RGB（不因透明而跳过采样）。`shader` 模式会在每个 RT 相机每帧把自定义天空盒 bake 成六个环境面；`cubemap` 模式直接把六面贴图绑定为环境；`solidColor` 模式使用 `clearColor`。
- 栅格环境光：光栅 `mesh.frag` 从同一相机天空盒取漫反射环境光（cubemap 用六面平均色，`solidColor` 用 `clearColor`，`shader` 模式每帧用六面 16×16 小探针取平均色）并加到表面漫反射项；不再使用内置 `skyColor` 渐变。光栅天空盒背景本身是无光照的。
- 引擎不再在场景没有 Light 时补默认方向光。无直接灯光时，光栅物体由天空盒环境光照明，光追物体通过次级射线反弹到天空盒获得照明。
- 自定义 RT shader 仍可忽略新的 set 2 环境与扩展 push constant 字段；内置 `rt.comp` 使用这些扩展。`skyboxTime` 与 `skyboxVariant` 同时用于可见背景和 RT 环境 bake。

## 5. 编辑器体验

### 5.1 Camera Inspector

在 **Camera** 组件中增加一个 **Skybox** 分组：

- 一个 `skyboxMode` 下拉框，选项为 **Solid Color**、**Cubemap**、**Skybox Shader**。
- 一个 **Clear Color** RGBA 字段。各模式下都显示，因为它是三种模式的共同基础背景。其 alpha 是透明控制。
- 当模式为 **Cubemap** 或 **Skybox Shader**：
  - 一个相对于 `Assets/Skyboxes/` 的 **Skybox JSON** 路径字段，可从 Files 面板拖入 JSON。
- 当模式为 **Skybox Shader**：
  - **Skybox Time** 和 **Skybox Variant** 有符号 32 位整数字段。
  - 简短说明：引擎原样传入这些值，单位由 shader 定义。
- 当模式为 **Solid Color** 时，JSON 路径和 shader 参数不相关；字段保留但忽略。建议隐藏或禁用非当前模式字段。
- 切换下拉框不会清空其他模式的值，切回来时恢复。

下拉框是 `SkyboxMode` 枚举的唯一 UI 控件。

### 5.2 工程与 Files 集成

- 新工程包含空的 `Assets/Skyboxes/` 目录。
- Files 面板像其他资产目录一样显示 `Assets/Skyboxes/`。
- Camera 的 Skybox JSON 字段接受从 Skyboxes 树拖入的 `.json` 拖拽载荷。
- F2 重命名同步更新相机 `skybox` 路径和天空盒 JSON 内的相对路径。Skyboxes 根目录禁止重命名。
- 编辑器不创建或编辑天空盒 JSON/图片；与 shader 资产一样由外部工具编辑。后续资产创建 UI 不在本设计范围内。

## 6. 序列化、代码生成与兼容性

- camera JSON 增加可选字段：`skyboxMode`、`skybox`、`skyboxTime`、`skyboxVariant`、`clearColor`。
- 缺失字段按第 1 节默认值加载，产生透明相机背景。
- 更新后的编辑器能读取旧工程。旧版编辑器的严格 JSON 解析器可能拒绝新字段；这是当前数据格式的前向兼容限制。若仅追加可选字段，工程格式版本可保持 1，除非要求旧二进制兼容。
- 代码生成器输出新相机字段的赋值，引擎 `Camera` 结构需提供同名同类型字段。
- `skyboxTime`/`skyboxVariant` 生成为有符号整数字面量。生成 C++ 时必须避免最小 int32 值的字面量溢出。
- 编辑器预览使用的工程相机和生成的可执行程序都必须相对工程的 `Assets/Skyboxes/` 目录加载天空盒 JSON。

## 7. 校验与回退

工程数据解析错误：

- `skyboxMode` 未知或无效。
- `skyboxTime`、`skyboxVariant` 不是整数或超出有符号 32 位范围。
- `clearColor` 不是四个有限数值组成的数组。
- `clearColor.a` 不在 `[0, 1]` 范围内。
- `skybox` 是绝对路径或逃出 `Assets/Skyboxes/`。

资产警告（不阻塞构建；渲染器回退到基础背景层）：

- `cubemap`/`shader` 模式下 `skybox` 为空。
- 天空盒 JSON 缺失、不可读、不是有效 JSON，或格式与所选模式不匹配。
- cubemap 面路径逃出 `Assets/Skyboxes/` 或指向缺失/不可读图片。值为省略、`null` 或 `""` 属于主动“无图片”，不产生警告。
- shader JSON 缺少 `fragment`，或引用的 SPV 缺失。

v1 尚未实现两处设计校验：面图片的正方形/尺寸一致性检查，以及对 SPIR-V 内容本身的解析检查。图片尺寸按文件实际大小加载；SPIR-V 不合法或无法创建管线时，运行时记录警告并回退到无天空盒层。

回退行为：

- 缺失/无效的 cubemap 或 shader 不产生天空盒层，背景为 `clearColor`。
- 缺失的单个面只在该方向 alpha 为 `0.0`，其他面正常渲染。
- `clearColor.a == 0.0` 且没有可见层时，相机背景透明。

## 8. 测试

数据/编辑器测试：

- 解析/序列化三种模式、默认值、缺省字段，以及 `skyboxTime`/`skyboxVariant` 的 int32 极值。
- 验证下拉框只选择枚举；切换模式保留非当前模式字段。
- 验证 F2 重命名更新相机 `skybox` 引用以及 cubemap/shader JSON 内部引用。
- 验证无图片面（省略、null、`""`）合法，写出但缺失的图片产生警告。

已在临时工程中手工验证：

- `clearColor.a == 0` 的相机在 image-tool 路径中输出透明图像，经 Canvas 显示后露出窗口背景；叠加半透明自定义天空盒层后颜色与预期一致。
- 自定义全屏 shader 和六面 cubemap 均能显示；光追相机的可见背景使用相同模式，主射线未命中处露出背景。
- 六个纯色面验证了 cubemap 的左右方向；上下方向仍需带标签的基准场景。

尚未完成的自动化覆盖：逐像素 `clearColor.a`/图片 alpha 组合断言、`skyboxTime`/`skyboxVariant` 的逐位校验、F2 重命名 UI、带标签的六面朝向基准。

## 9. 实施顺序

1. 增加相机字段、枚举、默认值、JSON 解析/序列化、代码生成、编辑器下拉框和字段、校验、工程目录创建以及 F2 引用更新。
2. 推广/生成每相机 RGBA 目标；在光栅/image-tool 路径实现 `clearColor` 与背景合成约定。
3. 增加天空盒资产加载（cubemap JSON 与 shader JSON）、全屏背景 pass 以及每相机 shader 参数。
4. 增加可正确处理 alpha 的 Canvas 展示，以及 RT 相机目标/背景合成；同时决定直接路径的迁移。
5. 完成 shader 模式在光追中的次级环境方案，或将该回退作为下一版本的已知限制。

## 10. 已决与遗留问题

- **光追次级环境（已实现）**：内置 `rt.comp` 的所有 miss 都采样相机天空盒；cubemap 直接绑定六面，`solidColor` 使用 `clearColor`，`shader` 模式每个 RT 相机每帧 bake 六个环境面。次级/反射/折射 miss 使用天空盒 RGB 并按“透明像素也返回颜色”的约定忽略 alpha。栅格模式只增加基于天空盒平均色的漫反射环境光，不做完整 IBL。
- **直接路径整体迁移（遗留）**：v1 保留直接绘制到 swapchain 的路径，逐相机绘制背景；只有 image-tool 路径生成可保留 alpha 的相机图像。彻底统一所有路径需要后续更大规模的目标/合成重构。
- **窗口透明（遗留）**：最终窗口保持不透明；透明相机像素露出引擎窗口背景。操作系统级透明窗口需要单独的平台/合成器设计。
- **六面朝向（已决）**：采用第 3.2 节的“从相机中心向外看”约定；上传不翻转纵向坐标。
- **未来更多参数（已决）**：使用 112 字节 push constant；v1 的两个有符号 32 位整数位于 `timeVariant.xy`，其余字段已在 block 中预留并填零。增加参数仍应提升格式/接口版本。
- **Shader 文件位置（已决）**：cubemap JSON 与 skybox-shader JSON/SPV 均位于 `Assets/Skyboxes/`，相机只有一个 JSON 路径。
- **有符号性（已决）**：`skyboxTime`、`skyboxVariant` 为有符号 32 位整数，按位传给 shader。

## 11. 实现说明

- 编辑器数据/解析/校验/代码生成/Inspector/工程目录/F2 引用更新已接入；`editor_data_tests` 包含天空盒字段、校验、代码生成和旧工程目录补建检查。
- 新增内置 shader：`skybox.vert`、`skybox_solid.frag`、`skybox_cubemap.frag`、`skybox_composite.frag`。编辑器构建项目时会补充缺失的内置 `.spv`，并强制刷新 `rt.comp.spv`、`mesh.frag.spv`、`mesh_oit.frag.spv`；新工程创建时直接复制全部 shader 模板。
- 自定义天空盒 shader 的每相机参数通过 112 字节 push constant 传入；v1 自定义天空盒 pipeline layout 没有 descriptor set。
- image-tool 路径为每台相机创建 RGBA 相机目标和临时天空盒层目标；天空盒层由固定管线或自定义 shader 渲染后，由 `skybox_composite` 执行精确 source-over 合成，支持 0、1 和中间 alpha。Canvas 显示启用直通 alpha 混合。
- 非 image-tool 路径逐相机绘制背景；窗口默认背景为不透明黑色 `(0, 0, 0, 1)`。内置 RT shader 自己采样相机天空盒并把合成后的背景 alpha 写入 RT 结果；自定义 RT shader 仍使用引擎预绘背景层。`CameraUniform` 增加线性 `skyboxAmbient` 字段（80→96 字节），`mesh.frag` 用它加入漫反射环境光，并把环境反射的硬编码渐变替换为该颜色。
- 引擎不再在无 Light 时补默认方向光。无直接灯光时，光栅物体只获得天空盒平均色环境光（加材质自带高光）；光追物体通过多次反弹到天空盒获得照明。`skyboxTime`/`skyboxVariant` 在 `shader` 模式下驱动可见背景和 RT 环境 bake；栅格的 shader 环境光用六面 16×16 小探针求平均，未做完整预滤波 IBL。
- 已知限制：未校验 cubemap 面图片尺寸和 SPIR-V 内容；image-graph 路径中的光追相机仍按光栅路径处理；自定义 RT shader 必须自行处理主射线未命中的 alpha；栅格环境光为平均色近似。
