# EngineG 编辑器设计

> 状态：设计草案 v1（2026-12）
> 配套文档：[项目结构设计](project-structure.md)
> 代码基线：`src/engine/Engine.cpp`（1865 行）、`src/test/`、空的 `src/editor/`

## 1. 目的与范围

本文定义 EngineG 编辑器（`engineg_editor`）的运行时架构、模块边界、关键数据结构与交互规范，作为后续实现的依据。项目目录、CMake 目标、磁盘工程格式与迁移步骤见配套文档。

编辑器不是"另一个引擎"，而是：

- 一个**场景查看/编辑客户端**：以引擎的场景、反射、序列化能力为基础；
- 一个**独立的宿主程序**：拥有自己的窗口、ImGui 上下文、项目管理与撤销栈；
- 一个**引擎的使用者**：只通过公共接口驱动渲染，不触碰 `vkCmd*`（ImGui 后端除外）。

因此本文的第一个结论是：**编辑器需要的底层能力必须从当前单文件 `Engine::Impl` 中拆出来**，否则编辑器只能复制渲染代码，形成两条无法维护的渲染路径。

## 2. 现状与约束

### 2.1 代码盘点

| 文件 | 规模 | 现状 | 对编辑器的阻塞点 |
| --- | --- | --- | --- |
| `src/engine/Engine.cpp` | 1865 行 | GLFW 窗口 + Vulkan 初始化 + swapchain + 管线 + 场景遍历 + 主循环，全部在 `Engine::Impl` | 私有实现，无法复用设备/交换链/管线；只能整个 `Engine` 用 |
| `src/engine/Engine.hpp` | 30 行 | 仅 `shouldClose/update/render/rootObject` | 没有渲染目标、相机、资源等扩展点 |
| `src/engine/objects/BasicObject.hpp` | 22 行 | 虚继承属性 + 借用子节点指针 | 无身份（ID）、无名称、无父指针、无所有权 |
| `properties/{Transform,Mesh,Camera}.hpp` | 19–26 行 | 纯数据 | 无反射，Inspector 与序列化无从下手 |
| `src/test/` | 3 个头文件 + `main.cpp` | 栈上场景，`TestRoot` 持有子对象 | 场景没有通用表示，不能从文件加载 |
| `src/editor/`（3 个文件） | 0 字节 | 占位 | — |
| `src/engine/shaders/*_spv.hpp` | 手写嵌入 SPIR-V | 预先转换并提交到仓库的 SPIR-V 数组 | 构建流程未定义，无法热重载 |
| `CMakeLists.txt` | 38 行 | 单库 `engineg` + 示例 `test`；全局 `include_directories`；覆盖 `CMAKE_BINARY_DIR` | 无编辑器目标、无测试、无资源/着色器构建规则 |

### 2.2 硬约束

1. **渲染目标写死为 swapchain**：`recordCommandBuffer` 直接使用 `framebuffers_[imageIndex]`，没有离屏目标，无法把 3D 画面嵌进 UI 面板。
2. **相机语义未显式化**：目标语义是"每个 `Camera` 依次渲染成一次视图，各视图在屏幕上的区域不得重叠，重叠属未定义行为"；当前实现只取遍历到的第一个 `CameraProp`，`Camera::screenPosition` 完全没有被使用，也没有"相机 + 屏幕矩形 + 顺序"的视图抽象。
3. **对象无身份**：`BasicObject*` 裸指针既是引用又是选择键，删除/撤销后立即悬空；层级面板、选择集、命令栈都依赖稳定 ID。
4. **属性无反射**：`dynamic_cast` 只能回答"有没有"，不能回答"叫什么、怎么编辑、怎么写盘"。
5. **属性靠虚继承组合**：`registerProperty(MeshProp)` 展开为 `virtual public MeshProp`，一个类在编译期固定拥有哪些属性，**运行期无法增删组件**。
6. **无项目/资产概念**：网格顶点硬编码在 C++ 类里，场景没有文件格式。
7. **类型系统混用**：自有 `Vec3{double}` 与 `glm::vec3{float}` 并存，`Engine.cpp` 每帧转换。

### 2.3 可复用的部分

- GLFW + Vulkan 初始化、验证层、`checkVk` 错误处理；
- 物理设备筛选、交换链创建/重建、深度格式选择等基础设置；
- 管线布局（相机 UBO + push constant）与 GLSL 着色器逻辑；
- 网格惰性上传（`ensureMesh`）与场景父子矩阵遍历；
- LibraryLoader 依赖管理、MinGW 静态运行库、`.vscode` IntelliSense 生成。

这些代码应**搬迁**而不是重写：先做机械拆分，保持行为不变（见 §11 M0/M1）。

## 3. 目标

### 3.1 v1 功能范围（P0）

| 能力 | 验收口径 |
| --- | --- |
| 项目 | 新建/打开/保存项目；最近项目；未保存修改提示；自动保存 |
| 场景 | 新建/打开/保存场景；层级树增删改、拖拽父子、重命名、复制 |
| 视口 | 离屏渲染、窗口/面板缩放、自由相机（WASD + 右键视角）、网格、选中高亮 |
| 编辑 | 属性检视器（Transform/Mesh/Camera）、实时生效、数值输入、资产拾取 |
| 变换 | 移动/旋转/缩放 Gizmo，世界/局部空间，吸附 |
| 选择 | 视口点击拾取、层级树点选、多选、框选（P1） |
| 撤销 | 属性修改、创建、删除、重父级、重命名；拖拽合并为一条；撤销栈 ≥ 256 |
| 资产 | 资产面板浏览、外部文件导入、拖拽到视口/检视器、双击场景打开 |
| 运行 | Play/Stop（内存快照），Play 中场景只读 |
| 辅助 | 控制台日志、帧统计、设置、快捷键、中文字体 |

### 3.2 非目标（v1 明确不做）

- 脚本系统、动画、材质图、光照烘焙、粒子；
- 多窗口（ImGui multi-viewport）与多显示器 DPI 混合；
- 协作/版本控制集成、插件系统；
- 独立 `engineg_player` 的完整功能（先有可运行骨架，见配套文档）；
- 移动端/其他图形后端（OpenGL/D3D12）。

### 3.3 质量指标

| 指标 | 目标 |
| --- | --- |
| 交互帧率 | 1080p、100 个网格对象下 ≥ 60 FPS |
| 启动 | 冷启动到可交互 < 2 s（示例工程） |
| 编辑延迟 | 属性修改下一帧可见；Gizmo 无卡顿 |
| 稳定性 | 单次会话无验证层错误；异常退出不损坏场景文件 |
| 恢复 | 崩溃后可从自动保存恢复最近 5 分钟内容 |

## 4. 总体架构

### 4.1 分层

```text
┌──────────────────────────────────────────────────────────────┐
│ engineg_editor（编辑器进程）                                  │
│  EditorApp · Panels · CommandStack · Project · AssetDatabase  │
│  ImGuiLayer · EditorCamera · Gizmo · Picking                  │
└───────────────┬──────────────────────────────────────────────┘
                │ 使用公共接口（不直接调用 Vulkan）
┌───────────────▼──────────────────────────────────────────────┐
│ engineg::render（渲染编排，引擎内）                            │
│  SceneRenderer · RenderSettings · Camera · GridRenderer        │
└───────────────┬──────────────────────────────────────────────┘
                │
┌───────────────▼──────────────────────────────────────────────┐
│ engineg::gfx（Vulkan 封装，引擎内）                            │
│  VulkanContext · Swapchain · RenderTarget · Pipeline          │
│  MeshCache · ShaderLibrary · DeferredDeleter                  │
└───────────────┬──────────────────────────────────────────────┘
                │
┌───────────────▼──────────────────────────────────────────────┐
│ engineg::scene（对象模型与序列化，引擎内）                     │
│  Object · Transform · Property · Scene · SceneSerializer      │
└───────────────┬──────────────────────────────────────────────┘
                │
┌───────────────▼──────────────────────────────────────────────┐
│ engineg::core（基础设施）                                      │
│  Types · Reflect · Json · Log · Path · Result                  │
└──────────────────────────────────────────────────────────────┘
```

### 4.2 依赖规则（评审时强制执行）

1. `core` 不依赖任何上层模块。
2. `scene` 只依赖 `core`；**不依赖 Vulkan、GLFW、ImGui**。
3. `gfx` 依赖 `core`；不依赖 `scene`。
4. `render` 依赖 `gfx` + `scene`。
5. `Engine`（示例门面）依赖 `render`；**不依赖 ImGui**。
6. `editor` 依赖引擎全部模块 + ImGui + ImGuizmo；不包含 `vkCmd*` 调用（ImGui 后端源码除外）。
7. `runtime`（player）依赖 `Engine` + `SceneSerializer`，不依赖 `editor`。
8. 禁止反向依赖；`src/engine` 中出现 `#include <editor/...>` 即视为构建失败（可在 CI 用 grep 检查）。

### 4.3 线程模型

v1 单线程：UI、场景更新、渲染记录、提交都在主线程。原因：

- Vulkan 单队列、单帧提交已经足够；
- ImGui 是单线程的；
- 资产导入是低频操作，先用同步 + 进度条，后续再引入 `std::future` + 主线程完成队列。

预留扩展点：`AssetDatabase::importAsync()` 返回 `AssetId` 占位，完成队列在 `EditorApp::frameBegin` 消费。**不在 v1 实现**，但接口按此形状设计，避免以后改签名。

### 4.4 编辑器与引擎的边界（关键）

| 能力 | 归属 | 说明 |
| --- | --- | --- |
| 窗口 | 编辑器 | 示例程序由 `Engine` 自建窗口；编辑器自建，引擎接收 `GLFWwindow*` |
| 设备/交换链 | 引擎 `gfx` | 编辑器只拿 `VulkanContext&`、`Swapchain&` |
| 场景 | 引擎 `scene` | 编辑器持有 `SceneDocument`（Scene + 路径 + 撤销栈） |
| 渲染到 UI 面板 | 引擎 `gfx::RenderTarget` | 编辑器负责把 `RenderTarget` 注册成 ImGui 纹理 |
| UI | 编辑器 | 引擎不链接 ImGui |
| 相机 | 引擎 `Camera` + `SceneView`（值类型） | 编辑器自由相机、场景相机都转成 `SceneView`（相机 + 屏幕矩形）传入渲染器 |
| 选择/拾取 | 编辑器 | 引擎只提供 picking 渲染通道与像素读回原语 |

## 5. 关键设计决策（ADR）

### ADR-1 对象模型：从"虚继承属性"改为"组合式组件"

**决定**：`Object` 是一个统一类型，固定持有 `Transform`，其余能力放入组件槽（示意；封装后的接口见 §6.2）：

```cpp
class Object {
public:
    ObjectId id;
    std::string name;
    ObjectId parent;
    std::vector<ObjectId> children;
    Transform transform;          // 必须有：层级/渲染都依赖
    bool visible = true;
private:
    std::array<std::unique_ptr<Property>, static_cast<std::size_t>(PropertyKind::Count)> properties_{};
};
```

**理由**：

- 编辑器必须支持运行期"添加/移除组件"，虚继承做不到；
- 统一 `Object` 让场景加载、复制、撤销、序列化只需要一套代码，**不需要类型注册表和对象工厂**；
- 去掉每帧 `dynamic_cast`；
- 组件种类用固定枚举，槽位数组 O(1) 访问，且序列化按 kind 名写盘，天然可扩展。

**代价**：需要迁移 `TestRoot/TestObject/TestCamera`（3 个小文件）与 `Engine.cpp` 的 `collectRenderItems`；属性访问从 `meshProp->mesh` 变为 `object.property<MeshProperty>()->mesh`。

**备选**：保留虚继承，为每种对象手写反射与工厂。改动小，但"Add Component"永远无法实现，且序列化需要维护 `type -> factory` 映射，长期成本更高。

### ADR-2 反射：双向访问者，而不是宏生成的偏移量表

**决定**：每个可编辑类型提供一个 `reflect(T&, Reflector&)` 重载，`Reflector` 是字段级访问者：

```cpp
class Reflector {
public:
    virtual void floatField(const FieldInfo&, float&) = 0;
    virtual void vec2Field (const FieldInfo&, glm::vec2&) = 0;
    virtual void vec3Field (const FieldInfo&, glm::vec3&) = 0;
    virtual void quatField (const FieldInfo&, glm::quat&) = 0;
    virtual void colorField(const FieldInfo&, glm::vec3&) = 0;
    virtual void boolField (const FieldInfo&, bool&) = 0;
    virtual void assetField(const FieldInfo&, AssetId&) = 0;
    virtual void enumField (const FieldInfo&, int&, std::span<const char* const> names) = 0;
    virtual ~Reflector() = default;
};
```

三个实现：

| 实现 | 用途 |
| --- | --- |
| `InspectorReflector` | 生成 ImGui 控件，读写字段 |
| `JsonWriteReflector` | 序列化为 `nlohmann::json` |
| `JsonReadReflector` | 从 JSON 读入，缺失字段保留默认值 |

**理由**：

- 避免 `offsetof`（`Mesh` 等含 `std::vector` 的类型非 standard-layout，跨编译器不可靠）；
- 读/写/UI 共用同一份字段声明，字段改名只改一处；
- 不引入代码生成器或宏魔法，调试直观；
- 字段元信息（标签、范围、拖拽速度）放在 `FieldInfo`，检视器与序列化共享。

**代价**：每种属性手写 10~20 行 `reflect`；新增字段只改声明处（外加可选的 UI 元信息）。

### ADR-3 视口：离屏 `RenderTarget` + ImGui 图像，而不是直接画到 swapchain

**决定**：3D 场景渲染到离屏颜色/深度目标，编辑器用 `ImGui::Image` 显示；最终 swapchain pass 只画 ImGui。

**理由**：

- 这是可停靠面板编辑器的主流做法（视口是面板的一部分，可拖动、缩放、切分）；
- 场景渲染与窗口解耦后，示例程序、player、编辑器共用同一条场景渲染路径；
- 便于以后加 Game 视图、材质预览、缩略图渲染。

**代价**：

- 需要管理 RT 尺寸、采样器、ImGui 纹理注册与延迟销毁（§7.5）；
- 多一次全屏合成，多一张颜色附件（可接受）；
- 交换链 pass 不再需要深度附件，反而简化。

### ADR-4 UI：Dear ImGui（docking 分支），通过 LibraryLoader 引入

**决定**：使用 Dear ImGui docking 分支，由 LibraryLoader 的 `imgui` recipe 预编译安装（`set(IMGUI_DOCKING ON CACHE BOOL ...)` 后 `load_package(imgui NONE NONE)`）；应用只编译自己用到的后端文件（`imgui_impl_glfw.cpp`、`imgui_impl_vulkan.cpp`）。v1 关闭 multi-viewport。

**理由**：

- ImGui 与现有 GLFW + Vulkan 技术栈直接兼容，官方有 `imgui_impl_glfw.cpp` / `imgui_impl_vulkan.cpp`；
- docking 是编辑器布局（层级/检视器/视口/控制台可停靠）的前提；
- 1.92 的新字体系统支持运行期字体缩放与 CJK 字形，对中文界面和资产名友好；
- LibraryLoader 的 `imgui` recipe 已在 2026-12-12（`e014f1a`）修复：改为 `PKG_CMAKE_TEMPLATE` 源码构建，产出 `libimgui.a`、头文件装入 `include/`、后端头/源装入 `imgui/backends`，并支持 `IMGUI_DOCKING` 切换 docking 分支。因此**不需要**再新增 `external/imgui` 子模块；
- 依赖统一走 `load_package()`，版本、包缓存、DLL 拷贝与 IntelliSense 仍由 loader 管理。

**代价**：

- docking 分支是移动目标（`PKG_VERSION` 为空），且包缓存不感知开关变化：切换 `IMGUI_DOCKING` / `IMGUI_SOURCE_VERSION` 后必须删除 `3rdparty/imgui-<toolchain>` 再 configure；
- ImGui 的文本型 UI 在长文本、输入法（IME）体验上弱于 Qt；v1 接受，CJK 字体必须内置；
- 后续升级 ImGui 可能带来 API 破坏（1.92 已改字体/纹理接口），升级需单独分支验证；
- ImGuizmo 仍然需要子模块或内置源码（LibraryLoader 没有对应 recipe）。

**备选**：Qt6（LibraryLoader 有 recipe）。优势是成熟控件与中文输入，代价是依赖体积、事件循环与 Vulkan 视口集成复杂、发布包巨大，且与"轻量工具"的项目气质不符。

### ADR-5 撤销：命令模式 + 属性级 JSON 快照

**决定**：所有可撤销操作实现 `Command`，压入 `CommandStack`；属性修改命令在**编辑开始时**记录属性 JSON，**编辑结束时**再记录一次，前后差异非空才入栈。

**理由**：

- 属性数量少、单属性快照小（几十字节到几 KB），实现极简；
- 天然支持"拖拽一次 = 一条撤销"（`IsItemDeactivatedAfterEdit` 提交）；
- 与序列化复用同一套反射，不需要为每种字段写 undo 代码；
- 结构操作（创建/删除/重父级）保存子树 JSON + 父 ID + 索引，撤销时按原 ID 重建。

**代价**：撤销栈内存随场景规模增长（上限 256 条 + 单条上限保护）；二进制大字段（如顶点数组）不放入快照，只存资产引用。

### ADR-6 拾取：GPU ID buffer

**决定**：点击时把对象 ID 渲染到 `R32_UINT` 目标，读回光标下 1 像素；结果为 0 表示未命中。

**理由**：

- 对任意网格 O(1) 命中，无需 CPU 射线求交与 BVH；
- 与场景渲染共用矩阵与可见性规则，结果一致；
- 拾取只在点击帧发生，读回代价可忽略（v1 进一步改为延迟一帧读回，见 §8.5）。

**代价**：需要额外管线与读回路径；v1 用"下一帧取结果"的延迟读回避免卡顿（§8.5）。

### ADR-7 序列化：JSON + 稳定 ID

**决定**：项目文件、场景文件、资产 `.meta` 全部使用 UTF-8 JSON；对象使用 32 位稳定 ID；几何与变换统一 `float`。

**理由**：

- 可 diff、可手改、可写测试；场景规模（< 10k 对象）下解析耗时可接受；
- 稳定 ID 让撤销、选择、资产引用在保存/加载/删除后依然有效；
- 需要时可在 JSON 之上加二进制缓存（导入网格），不改变源格式。

## 6. 场景与对象模型

### 6.1 基础类型

```cpp
namespace engineg {

using ObjectId = std::uint32_t;
inline constexpr ObjectId kInvalidObject = 0;

using AssetId = std::uint64_t;
inline constexpr AssetId kInvalidAsset = 0;

using Vec2 = glm::vec2;
using Vec3 = glm::vec3;
using Vec4 = glm::vec4;
using Quat = glm::quat;

} // namespace engineg
```

删除自有 `Vec2/Vec3/Vec4`（double 版），统一 `glm`（float）。原因：渲染、Gizmo、ImGui 全部使用 float；double 只在 CPU 几何处理有意义，v1 不需要。

### 6.2 属性与对象

```cpp
enum class PropertyKind : std::uint32_t {
    Mesh = 0,
    Camera,
    Light,        // v1.1 预留，v1 可只声明不实现
    Count
};

class Property {
public:
    virtual ~Property() = default;
    virtual PropertyKind kind() const = 0;
    virtual std::unique_ptr<Property> clone() const = 0;
    virtual void reflect(Reflector&) = 0;
};

enum class Primitive : std::uint32_t { None = 0, Cube, Sphere, Plane };

class MeshProperty final : public Property {
public:
    PropertyKind kind() const override { return PropertyKind::Mesh; }
    std::unique_ptr<Property> clone() const override;
    void reflect(Reflector&) override;

    AssetId meshAsset = kInvalidAsset;      // 资产引用；为空时使用 primitive
    Primitive primitive = Primitive::Cube;  // None/Cube/Sphere/Plane
    glm::vec3 color{0.85f, 0.52f, 0.28f};
    bool castShadow = true;                 // 预留
};

class CameraProperty final : public Property {
public:
    PropertyKind kind() const override { return PropertyKind::Camera; }
    std::unique_ptr<Property> clone() const override;
    void reflect(Reflector&) override;

    float fov = glm::radians(60.0f);
    float nearPlane = 0.1f;
    float farPlane = 1000.0f;
    glm::vec2 screenPosition{0.0f, 0.0f};   // 该视图的屏幕位置；矩形尺寸规则待定（§13）
    bool primary = true;                    // 游戏视图使用的主相机
};
```

`Transform` 是对象的内建成员而非组件，因为它参与层级与世界矩阵，且不可移除：

```cpp
struct Transform {
    glm::vec3 translate{0.0f};
    glm::quat rotate{1.0f, 0.0f, 0.0f, 0.0f};   // w, x, y, z（glm 构造顺序）
    glm::vec3 scale{1.0f};

    glm::mat4 matrix() const;                   // translate * rotate * scale
};
```

> 注意：写盘统一用 `[x, y, z, w]` 顺序，与 `glm::quat` 内部存储一致，避免读盘时再转换。

```cpp
class Object {
public:
    ObjectId id() const noexcept;
    const std::string& name() const noexcept;
    void setName(std::string name);

    ObjectId parent() const noexcept;
    const std::vector<ObjectId>& children() const noexcept;

    Transform& transform() noexcept;
    const Transform& transform() const noexcept;

    bool visible() const noexcept;
    void setVisible(bool visible) noexcept;

    Property* property(PropertyKind kind) noexcept;
    const Property* property(PropertyKind kind) const noexcept;

    template <class T>
    T* property() noexcept;                     // 按 kind 静态断言查找

    template <class T, class... Args>
    T& add(Args&&... args);                     // 槽位为空时创建，否则抛 logic_error

    void remove(PropertyKind kind);

private:
    friend class Scene;

    ObjectId id_ = kInvalidObject;
    std::string name_ = "Object";
    ObjectId parent_ = kInvalidObject;
    std::vector<ObjectId> children_;
    Transform transform_{};
    bool visible_ = true;
    std::array<std::unique_ptr<Property>, static_cast<std::size_t>(PropertyKind::Count)> properties_{};
};
```

设计约束：

- **同一 kind 至多一个组件**（槽位数组保证）；需要多个同类组件时，后续引入 `std::vector<std::unique_ptr<Property>>` + kind 内序号，v1 不做。
- 组件的构造/析构只发生在 `Scene` 的编辑操作中，属性指针在场景修改后可能失效，**UI 不得跨帧缓存 `Property*`**（缓存 `ObjectId` + `PropertyKind`）。
- `Object` 不可复制，只能通过场景 API 创建/删除。

### 6.3 场景与层级

```cpp
class Scene {
public:
    Scene();
    ~Scene();

    static constexpr std::size_t kAppendChild = static_cast<std::size_t>(-1);

    ObjectId root() const noexcept;

    Object* find(ObjectId id) noexcept;
    const Object* find(ObjectId id) const noexcept;

    const std::vector<ObjectId>& order() const noexcept;   // 稳定的展示/渲染顺序

    ObjectId createObject(ObjectId parent, std::string name);
    void destroyObject(ObjectId id);                        // 连同子树
    void reparent(ObjectId child, ObjectId parent, std::size_t index = kAppendChild);

    glm::mat4 worldMatrix(ObjectId id) const;               // 含隐藏对象的矩阵
    std::vector<ObjectId> subtree(ObjectId id) const;

    // 重建（反序列化/撤销删除）：保留原 ID，不触发新 ID 分配
    ObjectId restoreObject(ObjectId id, ObjectId parent, std::size_t index);

private:
    std::unordered_map<ObjectId, std::unique_ptr<Object>> objects_;
    std::vector<ObjectId> order_;
    ObjectId root_ = kInvalidObject;
    ObjectId nextId_ = 1;
};
```

不变量：

1. `root()` 永远有效，根对象无父、不可删除；
2. 父的 `children` 与子的 `parent` 双向一致；
3. 同一场景内 ID 唯一；删除后 ID 不复用（`nextId_` 单调递增，加载时取 `max(id)+1`）；
4. 世界矩阵 = 父世界矩阵 × 本地矩阵，根为本地矩阵；
5. 场景不强制存在相机：渲染器只消费调用方传入的 `SceneView` 列表；"游戏视图"是否可用由编辑器/player 决定。

> 与现状的差异：`Engine` 不再扫描"第一个 CameraProp"，而是收集场景中所有 `CameraProperty` 生成视图列表，按顺序逐个渲染；无相机时回退默认视图并告警。

### 6.4 反射协议

```cpp
struct FieldInfo {
    const char* label;        // 显示名，英文，"Position" 等
    const char* tooltip = nullptr;
    double minValue = 0.0;    // min == max 表示无范围
    double maxValue = 0.0;
    double speed = 0.1;       // 拖拽灵敏度
    bool color = false;       // vec3 按颜色显示
};

void reflect(Transform&, Reflector&);
void reflect(MeshProperty&, Reflector&);
void reflect(CameraProperty&, Reflector&);
```

`InspectorReflector` 对 `vec3Field` 使用 `ImGui::DragFloat3`，对 `quatField` 以欧拉角呈现（内部保持四元数，编辑时转换并归一化），对 `assetField` 显示资产名 + 拾取按钮。

字段顺序即显示顺序；分组用 `Reflector::beginGroup("Transform")` / `endGroup()`。

### 6.5 世界变换与矩阵

- 本地矩阵：`glm::translate(t) * glm::mat4_cast(q) * glm::scale(s)`；
- 世界矩阵逐级相乘，`Scene::worldMatrix` 沿父链回溯（v1 直接递归，深度 < 100 可接受）；
- 渲染遍历与编辑器 Gizmo 使用同一份世界矩阵，避免"编辑器与画面不一致"。

### 6.6 序列化

场景加载/保存由 `SceneSerializer` 负责，格式见[项目结构设计 · 工程格式](project-structure.md#6-工程project磁盘格式)。

要点：

- 保存顺序按 `order_`，保证 diff 稳定；
- 属性写入 `properties` 数组，元素 `{ "type": "Mesh", ... }`；
- 加载采用两遍：先创建所有对象并恢复 ID，再按 `parent` 建链；非法父级/资产缺失记录警告并修复（挂到根、清空引用）；
- 保存失败不破坏原文件：写 `.tmp` → `fsync`（尽力）→ `rename` 覆盖，并保留一份 `.bak`。

## 7. 渲染层

### 7.1 从 `Engine::Impl` 拆分

| 新模块 | 职责 | 来源于 |
| --- | --- | --- |
| `VulkanContext` | instance、debug messenger、surface、物理/逻辑设备、队列、命令池、内存类型查找、一次性提交 | `createInstance` … `createCommandPool` |
| `Swapchain` | 交换链、image view、获取/呈现、重建、格式选择 | `createSwapchain`、`createImageViews`、`recreateSwapchain` |
| `RenderTarget` | 颜色/深度附件、framebuffer、尺寸、采样器、描述符 | 新增（原 depth/framebuffer 逻辑） |
| `Pipeline` | 着色器模块、管线布局、图形管线、描述符集布局 | `createGraphicsPipeline` 等 |
| `MeshCache` | 按资产/图元缓存顶点/索引缓冲 | `ensureMesh` |
| `SceneRenderer` | 按视图遍历场景、UBO、push constant、绘制、拾取通道 | `collectRenderItems` + `recordCommandBuffer` |
| `Engine` | 门面：窗口 + 上下文 + 交换链 + 全窗口 RT + 合成 + 主循环 | 保留 API |

`Engine` 的示例路径也改为"渲染到全窗口 RT → 全屏三角形 blit 到 swapchain"，与编辑器共用 `SceneRenderer`，避免两套绘制代码。区别只在于编辑器把 RT 交给 ImGui 显示，示例直接 blit。

### 7.2 帧同步

- `kFramesInFlight = 2`；每帧一个 fence、一个 imageAvailable、一个 renderFinished；
- 每帧一个命令缓冲，**场景 pass 与 UI pass 在同一命令缓冲内**，一次提交；
- 相机 UBO 每视口 × 每飞行帧一份，避免写正在读取的缓冲；
- 交换链重建、RT 重分配通过 `DeferredDeleter` 延迟到对应 fence 之后释放；
- 调试构建默认开验证层，任何验证错误视为 bug（CI 不跑图形，本地验收）。

### 7.3 渲染目标

```cpp
class RenderTarget {
public:
    RenderTarget(VulkanContext&, VkFormat colorFormat, bool withDepth, std::uint32_t sampleCount = 1);
    ~RenderTarget();

    void requestResize(VkExtent2D extent);   // 下一帧开始时生效
    void applyPendingResize();               // 由渲染器在帧首调用

    VkExtent2D extent() const noexcept;
    VkImage colorImage() const noexcept;
    VkImageView colorView() const noexcept;
    VkImage depthImage() const noexcept;
    std::uint64_t revision() const noexcept; // 每次重建 +1，供纹理注册判断

private:
    // 多采样时 colorImage() 返回 resolve 目标
};
```

约定：

- 颜色格式与交换链一致（`VK_FORMAT_B8G8R8A8_UNORM` 或 `R8G8B8A8_UNORM`），保证 ImGui 采样无格式转换；
- 深度 `D32_SFLOAT`；MSAA 可选 4x，resolve 后供采样；
- 尺寸下限 1×1，最小化窗口时不创建 0 尺寸附件；
- RT 不直接暴露 ImGui 类型，编辑器通过 `ViewportTexture` 包装。

### 7.4 管线

| 管线 | 用途 | 要点 |
| --- | --- | --- |
| `mesh` | 场景网格 | 相机 UBO（set 0）+ push constant（model、color）；深度测试/写入 |
| `grid` | 地面网格 | line list；深度测试开、写入关；世界空间，随相机远移 |
| `picking` | 拾取 | 输出 `R32_UINT` 对象 ID；无光照；可选深度 |
| `fullscreen` | 示例门面合成 | 全屏三角形采样 RT |
| `outline`（v1.1） | 选中描边 | 模板缓冲，v1 先用包围盒线框 |

着色器从 `src/engine/shaders/*.vert/.frag` 构建期编译为 `.spv`，构建后复制到运行目录 `resources/shaders/`，运行期由 `ShaderLibrary` 读取（见配套文档）。相比嵌入 `_spv.hpp`：

- 构建规则清晰，改 shader 即重编；
- 支持编辑器内热重载（v1.1：监听文件变化，重建管线）；
- 仓库不再提交数百 KB 生成代码。

### 7.5 与 ImGui 的合成（顺序与生命周期）

编辑器一帧的 GPU 顺序：

```text
帧首
  wait fence(currentFrame)
  flush deferred deletes
  apply pending RT resizes            ← 上一帧 UI 记录的尺寸
  ImGui NewFrame
  ... 面板绘制（Viewport 记录期望尺寸，画 Image，处理输入）
  ImGui::Render → ImDrawData
  记录命令缓冲：
    for each visible viewport:
        scene pass（RT：颜色 + 深度，网格 + 网格线 + 选中包围盒）
        transition RT color → SHADER_READ_ONLY
    swapchain pass:
        clear + ImGui_ImplVulkan_RenderDrawData
  提交 → 呈现
```

**纹理注册**：`ViewportTexture` 在 RT 创建后调用 ImGui Vulkan 后端注册纹理（`ImGui_ImplVulkan_AddTexture`，或 1.92 之后的等价接口），得到 `ImTextureID`；RT 重建时先注销旧 ID、注册新 ID。

**为什么 resize 必须延后一帧**：如果在本帧 UI 已记录 `ImDrawData`（引用旧 `ImTextureID`）之后销毁旧 RT，最终 pass 会采样已销毁的图像，验证层直接报错。因此：

1. 面板在 `draw` 中只调用 `requestResize`，并继续显示旧纹理；
2. 帧首统一应用 resize，注销/注册纹理，旧资源进入延迟删除队列；
3. 下一帧 UI 自然使用新尺寸与新纹理。

代价是缩放时画面延迟一帧，视觉不可感知；收益是同步简单、无悬空句柄。

> 双缓冲细节：`kFramesInFlight = 2` 时，上一帧的 `ImDrawData` 可能仍在飞行。注销旧纹理前必须确认**两个** fence 都已完成（resize 频率低，直接等待可接受），或者为每个飞行帧各注册一份纹理描述符。设计上选前者，实现更简单。

### 7.6 相机与视图

```cpp
struct Camera {
    glm::vec3 position{0.0f, 1.0f, 5.0f};
    glm::quat orientation{1.0f, 0.0f, 0.0f, 0.0f};
    float fov = glm::radians(60.0f);
    float nearPlane = 0.1f;
    float farPlane = 1000.0f;
    float aspect = 16.0f / 9.0f;

    glm::mat4 view() const;
    glm::mat4 projection() const;
    glm::mat4 viewProjection() const;
};

// 一次绘制 = 相机 + 它在目标上的屏幕矩形
struct SceneView {
    Camera camera;
    VkRect2D rect;   // 由调用方保证互不重叠；重叠区域行为未定义
};
```

- 场景中的每个 `CameraProperty` 对应一个视图：渲染器按场景顺序遍历视图，每个视图设置 `vkCmdSetViewport` / `vkCmdSetScissor` 后重绘一遍场景；
- **重叠未定义**：引擎不做裁剪、混合或顺序保证；分屏/画中画由使用方保证矩形不重叠；
- 编辑器自由相机是编辑器自己的 `SceneView`，不进入场景相机序列；Game 视图使用场景相机列表；
- 相机约定看向本地 `-Z`；`aspect` 由视图矩形尺寸计算，RT 尺寸变化时更新；
- `Camera::screenPosition` 只给出视图原点，矩形宽高规则待定（见 §13）。

## 8. 编辑器应用

### 8.1 启动流程

```text
main(argc, argv)
 └─ EditorApp::run()
     ├─ 解析参数：--project/--scene/--log-level
     ├─ glfwInit / 创建窗口（GLFW_NO_API）
     ├─ VulkanContext（验证层：Debug 默认开）
     ├─ Swapchain
     ├─ ImGuiLayer::init（上下文、字体、主题、docking、后端）
     ├─ Settings::loadGlobal（全局偏好、最近项目）
     ├─ 打开项目（参数 > 最近项目 > 欢迎界面）
     │   └─ Project::open：读 project.engineg、扫描资产、打开起始场景、加载 layout.ini
     ├─ 主循环
     └─ 关闭：提示未保存 → 保存布局/设置 → 逆序销毁
```

启动失败（Vulkan/项目/资产）时：

- 记录日志到 `logs/editor.log`；
- 弹出一个不依赖主循环的错误面板（ImGui 最小上下文）或 Windows `MessageBox`；
- 退出码非 0。

### 8.2 主循环

```cpp
while (!glfwWindowShouldClose(window)) {
    glfwPollEvents();
    if (glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
        glfwWaitEvents();
        continue;
    }

    const double now = glfwGetTime();
    const float dt = static_cast<float>(now - lastTime_);
    lastTime_ = now;

    frame_.begin();                 // fence、延迟删除、resize
    imgui_.beginFrame();            // NewFrame + DockSpace + 菜单栏

    for (auto& panel : panels_) {
        if (panel->visible()) panel->draw(context_);
    }

    if (context_.document->isPlaying()) {
        context_.document->update(dt);
    }

    ImDrawData* drawData = imgui_.endFrame();   // ImGui::Render
    renderer_.renderViewports(context_);        // 3D 离屏 pass + 纹理状态
    renderer_.composite(drawData);              // swapchain pass（ImGui）
    renderer_.present();

    frame_.end();
    updateWindowTitle(dt);                      // 可选：标题显示 FPS/场景名
}
```

顺序要点：

1. **UI 先于 3D**：视口尺寸、gizmo 操作、拾取请求都来自本帧 UI；
2. **3D 先于最终合成**：ImGui 的图像引用本帧渲染结果；
3. 场景更新在 UI 之后、3D 之前，保证"这一帧看到的画面反映这一帧的编辑"；
4. 渲染资源（RT/纹理）的创建/销毁集中在 `frame_.begin()`，避免帧中变更。

无项目时（欢迎界面）`context_.document == nullptr`：循环照常，但跳过 `isPlaying/update`、视口渲染与场景相关面板，只画欢迎界面；打开项目后再启用场景路径。

### 8.3 面板

所有面板实现统一接口，由 `EditorApp` 注册与排序：

```cpp
class Panel {
public:
    virtual ~Panel() = default;
    virtual const char* name() const = 0;
    virtual void draw(EditorContext&) = 0;
    virtual bool visible() const { return visible_; }
    virtual void setVisible(bool visible) { visible_ = visible; }
    virtual const char* windowId() const { return name(); }   // ImGui 窗口 ID
protected:
    bool visible_ = true;
};
```

| 面板 | 职责 | 关键交互 |
| --- | --- | --- |
| `MenuBarPanel` | 文件/编辑/创建/窗口/帮助 | 快捷键提示、最近项目 |
| `HierarchyPanel` | 场景树、搜索、重命名、拖拽重父级、显隐/锁定 | 右键菜单：创建/复制/删除/聚焦 |
| `InspectorPanel` | 名称、Transform、组件列表、添加/移除组件 | 数值拖拽、颜色、资产拾取 |
| `ViewportPanel` | 3D 图像、工具栏、Gizmo、相机导航、拾取 | 右键视角、WASD、F 聚焦 |
| `AssetsPanel` | 目录树 + 列表、导入、拖拽 | 双击场景打开、拖到视口创建对象 |
| `ConsolePanel` | 日志级别过滤、搜索、清空 | 错误计数徽标 |
| `StatsPanel` | 帧时间、对象数、绘制/三角形数、RT 尺寸 | 实时刷新 |
| `WelcomePanel` | 最近项目、新建/打开 | 无项目时显示 |

`ViewportPanel` 特殊：它既画 UI，又持有 `RenderTarget`、`EditorCamera`、`GizmoController`、`ViewportTexture`，并在 `renderViewports` 阶段被渲染器访问。接口上通过 `SceneViewport` 抽象暴露给渲染器，避免渲染器依赖具体面板类型。

### 8.4 默认布局

无布局文件时用 `ImGui::DockBuilder` 程序化生成：

```text
┌─────────────────────────────────────────────────────────────┐
│ 菜单栏                                                       │
├──────────────┬──────────────────────────────┬───────────────┤
│ Hierarchy    │ Viewport                     │ Inspector     │
│              │  （工具栏 + 3D 图像）         │               │
├──────────────┤                              │               │
│ Assets       │                              │               │
│              ├──────────────────────────────┴───────────────┤
│              │ Console / Stats（Tab 合并）                   │
└──────────────┴──────────────────────────────────────────────┘
```

- 布局保存在项目 `settings/layout.ini`，随项目走；
- `Window` 菜单可恢复默认布局；
- 关闭面板不销毁状态（相机位置、滚动位置保留）。

### 8.5 选择、拾取与 Gizmo

**选择模型**：

```cpp
class Selection {
public:
    void clear();
    void select(ObjectId id, bool additive);
    void deselect(ObjectId id);
    bool contains(ObjectId id) const;
    ObjectId active() const;                       // 检视器显示的对象
    const std::vector<ObjectId>& items() const;
private:
    std::vector<ObjectId> items_;
    ObjectId active_ = kInvalidObject;
};
```

v1 检视器只显示 `active`；多选用于删除/复制/聚焦；多对象编辑（P1）后续再加。

**拾取流程（延迟一帧）**：

1. 视口左键按下且未被 Gizmo 捕获 → 记录 `pendingPick = {viewportId, pixel}`；
2. `renderViewports` 阶段渲染 picking pass（ID → `R32_UINT`），提交一次 1×1 读回；
3. 下一帧 `frame_.begin()` 检查 fence，若完成则设置选择；
4. 未命中（ID=0）且非 additive → 清空选择。

这样点击不会阻塞 GPU 等待，也避免 `vkDeviceWaitIdle`。

> 拾取只在编辑器当前显示的 `SceneView` 内进行；运行时多相机视图的重叠区域属于未定义行为，不参与拾取。

**Gizmo**：

- 使用 ImGuizmo（子模块），v1 支持 Translate/Rotate/Scale、World/Local、吸附；
- 只在视口 hovered 或正在拖拽时拦截鼠标；
- 拖拽开始（`ImGuizmo::IsUsing()` 由 false→true）记录选中对象 Transform JSON；
- 拖拽结束（true→false）比较差异，非空则压入 `SetTransformCommand`；
- 多选时以 active 对象为支点变换其余对象（v1 可先只变换 active，P1 扩展）；
- `Ctrl` 吸附：平移 0.25、旋转 15°、缩放 0.1。

**相机导航**：

| 操作 | 行为 |
| --- | --- |
| 右键拖拽 | 转动视角（yaw/pitch，pitch 限制 ±89°） |
| 右键 + WASD/QE | 前后左右上下移动，`Shift` 加速，`Alt` 减速 |
| 中键拖拽 | 平移（沿相机右/上方向） |
| 滚轮 | 前进/后退（按当前速度比例） |
| `F` | 聚焦选中对象（包围盒中心 + 距离自适应） |
| `Home` | 重置相机到默认视角 |

### 8.6 命令与撤销

```cpp
class Command {
public:
    virtual ~Command() = default;
    virtual const char* label() const = 0;
    virtual void redo(SceneDocument& document) = 0;
    virtual void undo(SceneDocument& document) = 0;
    virtual bool mergeWith(const Command&) { return false; }
};

class CommandStack {
public:
    explicit CommandStack(SceneDocument& document);   // 栈与文档同生命周期

    void push(std::unique_ptr<Command> command);   // 立即执行 redo
    bool undo();
    bool redo();
    void clear();
    bool canUndo() const;
    bool canRedo() const;
    std::size_t index() const;                     // 当前游标
    const char* undoLabel() const;

private:
    SceneDocument& document_;
    std::vector<std::unique_ptr<Command>> commands_;
    std::size_t cursor_ = 0;
    std::size_t limit_ = 256;
};
```

命令类型：

| 命令 | 记录内容 | 备注 |
| --- | --- | --- |
| `SetPropertyCommand` | 对象 ID、组件 kind、属性 JSON 前后 | 检视器通用；拖拽合并为一条 |
| `SetTransformCommand` | 对象 ID、Transform JSON 前后 | Gizmo 专用，便于显示 "Move Cube" |
| `CreateObjectCommand` | 父 ID、索引、子树 JSON（含 ID） | 撤销=删除刚创建的对象 |
| `DestroyObjectCommand` | 子树 JSON、父 ID、索引 | 撤销=按原 ID 恢复 |
| `ReparentCommand` | 对象 ID、旧/新父、旧/新索引 | 拖拽层级树 |
| `RenameCommand` | 对象 ID、旧/新名称 | 双击重命名 |

撤销栈与"脏"标记：

```cpp
bool SceneDocument::isDirty() const {
    return commands_.index() != savedIndex_;
}
```

保存后 `savedIndex_ = commands_.index()`；撤销回保存点自动变干净，符合用户直觉。

`SetPropertyCommand` 的应用通过 `JsonReadReflector` 完成，保证与加载走同一条路径：

```cpp
void SetPropertyCommand::apply(const nlohmann::json& value, SceneDocument& document) {
    Object* object = document.scene().find(objectId_);
    if (object == nullptr) return;                     // 对象已被删除：命令失效
    Property* property = object->property(kind_);
    if (property == nullptr) return;
    JsonReadReflector reader(value);
    property->reflect(reader);
}
```

> 对象/组件被删除后，旧命令可能失效。`CommandStack` 在 `destroyObject` 时把引用该对象的命令标记为 `obsolete`，`undo` 跳过（或整栈清空，v1 采用"标记跳过"以避免误伤其他历史）。

### 8.7 文档生命周期

```cpp
class SceneDocument {
public:
    explicit SceneDocument(std::unique_ptr<Scene> scene, std::filesystem::path path);

    Scene& scene();
    const std::filesystem::path& path() const;
    bool isDirty() const;

    CommandStack& commands();
    void markSaved();

    bool isPlaying() const;
    void play();      // 序列化快照，进入只读
    void stop();      // 反序列化恢复，清空撤销历史
    void update(float dt);

private:
    std::unique_ptr<Scene> scene_;
    std::filesystem::path path_;
    CommandStack commands_;
    std::size_t savedIndex_ = 0;
    bool playing_ = false;
    std::string playSnapshot_;
};
```

文件操作流程（新建/打开/关闭/退出）：

1. 若 `isDirty()`，弹确认框：保存 / 不保存 / 取消；
2. 保存：`SceneSerializer::save` 原子写；失败则中止流程并提示；
3. 打开：反序列化到**临时场景**，成功后再替换当前文档（避免半加载状态）；
4. 关闭：清空命令栈、注销纹理、释放 RT。

### 8.8 Play / Stop

v1 采用**内存快照**，而不是另起进程：

```text
play()  : snapshot = SceneSerializer::toString(scene)
          playing = true；层级/检视器只读；命令栈冻结
stop()  : scene = SceneSerializer::fromString(snapshot)
          playing = false；命令栈清空；savedIndex 保持
```

- Play 中相机：视口自动切到场景主相机（可切回自由相机观察）；
- Play 中禁止编辑（避免"运行时状态"混入场景文件）；
- 以后要支持真正的独立运行，可在 `runtime` 目标中复用同一场景文件，编辑器通过子进程启动——接口上已经把"场景文件"作为边界，不影响 v1 设计。

### 8.9 日志与控制台

- 引擎与编辑器统一使用 spdlog（或轻量封装）；
- 三个 sink：控制台面板（内存环形缓冲，保留最近 2000 条）、`logs/editor.log`（滚动，5 MB × 3）、Debug 输出；
- 级别：trace/debug/info/warn/error；面板按级别过滤、按文本搜索；
- 错误发生时在状态栏显示红色计数，点击跳到控制台；
- 未捕获异常：记录日志 + 弹出错误框 + 尝试自动保存。

### 8.10 设置、主题、字体

`settings/editor.json`（项目级，便携）：

```json
{
  "theme": "dark",
  "fontScale": 1.0,
  "uiLanguage": "zh-CN",
  "autosaveMinutes": 5,
  "gizmoSize": 1.0,
  "cameraMoveSpeed": 4.0,
  "showGrid": true,
  "showStats": true
}
```

全局级 `%APPDATA%/EngineG/editor.json` 只存最近项目列表与窗口位置。

字体：

- 内置 `NotoSansSC-Regular`（CJK）+ `Inter`（拉丁）合并，图标字体（如 Font Awesome Free / Material Symbols）合并到同一图集；
- 1.92 的字体系统按 DPI 缩放；`glfwSetWindowContentScaleCallback` 时更新样式缩放；
- 中文字符串直接写在代码/资源里，v1 不做完整 i18n（预留 `tr()` 包装）。

## 9. 接口草案

### 9.1 引擎

```cpp
// engine/gfx/VulkanContext.hpp
class VulkanContext {
public:
    struct Config {
        const char* appName = "EngineG";
        bool enableValidation = true;
    };

    VulkanContext(GLFWwindow* window, const Config& config);
    ~VulkanContext();

    VkInstance instance() const noexcept;
    VkPhysicalDevice physicalDevice() const noexcept;
    VkDevice device() const noexcept;
    VkSurfaceKHR surface() const noexcept;
    VkQueue graphicsQueue() const noexcept;
    std::uint32_t graphicsFamily() const noexcept;
    VkCommandPool commandPool() const noexcept;

    std::uint32_t findMemoryType(std::uint32_t typeFilter, VkMemoryPropertyFlags properties) const;
    void submitOneShot(const std::function<void(VkCommandBuffer)>& recorder);
};
```

```cpp
// engine/render/SceneRenderer.hpp
struct RenderSettings {
    glm::vec3 clearColor{0.04f, 0.05f, 0.08f};
    bool grid = true;
    bool wireframe = false;
    bool drawSelection = true;
};

class SceneRenderer {
public:
    SceneRenderer(VulkanContext& context, VkFormat colorFormat, VkFormat depthFormat);
    ~SceneRenderer();

    void render(const Scene& scene, std::span<const SceneView> views, RenderTarget& target,
                const RenderSettings& settings, std::span<const ObjectId> selection);

    // 拾取：在指定视图内渲染 ID，读回单像素。返回 kInvalidObject 表示未命中。
    ObjectId pick(const Scene& scene, const SceneView& view, glm::vec2 pixel,
                  VkExtent2D targetExtent);

private:
    MeshCache meshes_;
    // 管线、布局、描述符、每视口 UBO 环
};
```

```cpp
// engine/Engine.hpp（示例门面，不含 ImGui）
class Engine {
public:
    Engine(Scene& scene, int width = 1280, int height = 720,
           const std::string& title = "EngineG");
    ~Engine();

    bool shouldClose() const;
    void update();
    void render();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
```

### 9.2 编辑器

```cpp
// editor/EditorApp.hpp
class EditorApp {
public:
    EditorApp();
    ~EditorApp();

    int run(int argc, char** argv);

private:
    void initWindow(const Options& options);
    void initVulkan();
    void initImGui();
    void shutdown();

    GLFWwindow* window_ = nullptr;
    std::unique_ptr<VulkanContext> context_;
    std::unique_ptr<Swapchain> swapchain_;
    std::unique_ptr<ImGuiLayer> imgui_;
    std::unique_ptr<EditorRenderer> renderer_;
    std::unique_ptr<Project> project_;
    std::unique_ptr<EditorContext> context_;
    std::vector<std::unique_ptr<Panel>> panels_;
};
```

```cpp
// editor/core/EditorContext.hpp
struct EditorContext {
    GLFWwindow* window = nullptr;
    VulkanContext* vulkan = nullptr;
    Project* project = nullptr;
    SceneDocument* document = nullptr;
    AssetDatabase* assets = nullptr;
    Console* console = nullptr;
    Settings* settings = nullptr;
    Selection selection;
};
```

```cpp
// editor/project/Project.hpp
class Project {
public:
    static std::unique_ptr<Project> create(const std::filesystem::path& root, std::string name);
    static std::unique_ptr<Project> open(const std::filesystem::path& root);
    ~Project();

    bool save();

    const std::filesystem::path& root() const noexcept;
    const std::string& name() const noexcept;

    AssetDatabase& assets() noexcept;
    SceneDocument& document() noexcept;

private:
    std::filesystem::path root_;
    std::string name_;
    SceneDocument document_;
    AssetDatabase assets_;
};
```

### 9.3 一次属性编辑的调用链

```text
InspectorPanel::draw
  ├─ 捕获 activation：JsonWriteReflector → before
  ├─ reflect(*property, inspector)
  │     └─ DragFloat3 修改 transform.translate
  └─ IsItemDeactivatedAfterEdit
        ├─ after = 序列化属性
        ├─ before != after ?
        └─ ctx.document->commands().push(SetPropertyCommand{id, kind, before, after})
              ├─ redo(document)：JsonReadReflector(after)
              └─ 渲染器下一帧读到新 Transform
```

## 10. 交互规范

### 10.1 快捷键

| 快捷键 | 功能 |
| --- | --- |
| `Ctrl+N` / `Ctrl+O` / `Ctrl+S` | 新建项目 / 打开项目 / 保存项目 |
| `Ctrl+Shift+S` / `Ctrl+Alt+S` | 项目另存为 / 场景另存为 |
| `Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z` | 撤销 / 重做 |
| `Ctrl+D` | 复制选中对象 |
| `Delete` | 删除选中对象（可撤销） |
| `F2` | 重命名 |
| `Ctrl+A` | 全选 |
| `Esc` | 取消选择 / 取消拖拽 |
| `Q` / `W` / `E` / `R` | 选择 / 移动 / 旋转 / 缩放 |
| `X` | 切换世界/局部坐标系 |
| `F` | 聚焦选中对象 |
| `Space`（Play 后） | 暂停/继续（v1.1） |
| `Ctrl+Space` | Play/Stop 切换 |
| `Ctrl+P` | 命令面板（v1.1） |

### 10.2 鼠标

| 区域 | 操作 | 行为 |
| --- | --- | --- |
| 层级树 | 左键 | 选择；`Ctrl` 多选 |
| 层级树 | 拖拽 | 重父级（显示插入指示线） |
| 检视器 | 拖拽数值 | 连续修改，释放时入栈 |
| 视口 | 左键 | 拾取；拖动 Gizmo |
| 视口 | 右键拖拽 | 相机视角 |
| 视口 | 中键拖拽 | 相机平移 |
| 视口 | 滚轮 | 推拉 |
| 资产面板 | 拖拽 | 拖到视口创建对象；拖到检视器替换资产 |

### 10.3 Gizmo 规则

- Gizmo 尺寸随相机距离等比缩放，屏幕空间大小稳定；
- 轴高亮色：X 红、Y 绿、Z 蓝；hover 时变亮；
- 拖拽中显示数值提示（位移/角度/缩放）；
- `Esc` 取消当前拖拽并恢复起始值（v1.1）；
- 吸附：`Ctrl` 临时开启；设置里可默认开启。

## 11. 里程碑

| 里程碑 | 内容 | 验收 | 预估 |
| --- | --- | --- | --- |
| M0 构建骨架 | C++20、CMake 多目标、着色器构建、ImGui 包接入、空编辑器窗口 + Dockspace | `engineg_editor` 启动显示空布局；`sample_hello_cube`（原 `test`）仍可运行 | 2–3 天 |
| M1 渲染拆分 | `gfx`/`render` 从 `Engine::Impl` 拆出；RT；网格/网格线/视图；示例门面迁移 | 示例画面与现状一致；编辑器视口显示场景（单视图） | 3–5 天 |
| M2 场景与检视 | 组合式对象模型、反射、层级面板、检视器、创建/删除/重命名 | 可增删对象、编辑 Transform/颜色并实时看到 | 5–7 天 |
| M3 撤销 | `CommandStack` 与 6 类命令；脏标记 | 连续 50 次编辑可完整撤销/重做；保存点判断正确 | 2–3 天 |
| M4 项目与序列化 | 项目/场景 JSON、资产 `.meta`、打开/保存/最近项目/自动保存 | 保存→重启→加载一致；异常中断不损坏文件 | 3–4 天 |
| M5 视口交互 | 自由相机、拾取、Gizmo、多选、复制粘贴 | 视口内选中/移动/旋转/缩放准确，延迟 < 1 帧 | 3–4 天 |
| M6 资产与运行 | 资产面板、OBJ/PNG 导入、拖拽创建、Play/Stop、控制台/统计 | 从空项目搭出一个小场景并保存重开 | 4–6 天 |

总计约 4–5 周（单人，按 6 小时/天有效编码估算）。M0–M2 是关键路径，M3/M4 可与 M5 部分并行。

## 12. 风险与缓解

| 风险 | 影响 | 缓解 |
| --- | --- | --- |
| `Engine.cpp` 拆分引入回归 | 示例黑屏/崩溃 | 机械搬迁、逐函数对照、每步跑示例 + 验证层；保留旧实现直到 M1 验收 |
| ImGui docking 分支 API 漂移 | 升级困难、构建失败 | 固定 tag、CI 记录版本；升级单独分支；只使用稳定 API |
| Vulkan 同步/生命周期错误 | 随机崩溃、验证层报错 | 单队列单提交、帧首集中销毁、延迟删除队列；Debug 强制验证层 |
| RT/ImGui 纹理悬空 | 缩放时崩溃 | resize 延后一帧 + 延迟删除（§7.5） |
| 对象 ID 与撤销不一致 | 撤销到已删除对象、场景损坏 | ID 单调不复用；命令标记 obsolete；删除命令保存完整子树 |
| JSON 场景规模变大 | 打开变慢 | 实测 10k 对象；必要时加二进制缓存/分块；v1 不优化 |
| 中文显示/输入法 | 界面豆腐块 | 内置 CJK 字体；IME 依赖 GLFW/ImGui 平台层，v1 接受基础输入 |
| 双精度→float 精度 | 大场景抖动 | 世界坐标 float 足够 v1 规模；后续可加相机相对坐标 |
| 范围蔓延 | 延期 | 严格按 §3.2 非目标裁剪；新需求进入 P1 清单 |

## 13. 开放问题（需要项目所有者确认）

1. **对象模型**：是否接受组合式 `Object`（ADR-1）？这会重写 `src/test` 的 3 个类和 `Engine.cpp` 的遍历逻辑。
2. **C++ 标准**：是否升到 C++20（GCC 15.2 完全支持）？若需兼容旧工具链可保持 17，仅失去 `std::span`/指定初始化等便利。
3. **ImGuizmo 引入方式**：ImGui 已由 LibraryLoader 提供，ImGuizmo 用子模块、vendored 源码，还是自己实现一套 Gizmo？
4. **Vulkan 版本**：是否接受把实例 API 版本升到 1.3 并使用 dynamic rendering（可少写大量 render pass 代码）？若目标机器包含较老显卡则保持 1.0 + render pass。
5. **界面语言**：v1 是否直接中文界面？还是先英文、预留 i18n？
6. **Player**：v1 是否需要独立的 `engineg_player.exe`（加载场景直接运行），还是编辑器内 Play 足够？
7. **场景格式**：JSON 是否可接受（对比二进制）？是否需要 diff 友好的多文件场景（每个对象一个文件）？
8. **资产引用**：是否采用 GUID + `.meta`（重命名安全，ADR-7），还是先用相对路径（实现更简单）？
9. **多相机视图的矩形**：`Camera::screenPosition` 的单位是像素还是 NDC？宽高从哪里来（新增字段，还是按目标尺寸推导）？这决定 `SceneView::rect` 怎么生成。
