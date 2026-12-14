# HXEngine 学习手册

> **不是 API 字典，也不是只讲“怎么点按钮”的使用说明。**  
> 这是一本从“能运行”到“能改动”的引擎学习路线：先建立整体心智模型，再沿着一条三角形、一帧、一个资源、一个场景逐层向下读代码，最后能自己新增渲染管线、场景字段、物理行为和编辑器面板。
>
> 配套阅读：
>
> - [完整使用说明书](USER_MANUAL.md)（功能操作）
> - [骨骼动画编辑器手册](SkeletalAnimationEditor.md)（骨骼/建模专题）
> - [架构说明](Architecture.md)（旧版架构速览，部分数据以本手册和当前源码为准）
> - [GLSL IDE](GLSL_IDE.md)（编辑器内做着色器）

---

## 0. 这本手册怎么读

### 0.1 三种读法

| 你的目标 | 建议路线 | 预计时间 |
|---|---|---|
| 只是想跑起来、看懂界面 | 第 1、2 章 → [USER_MANUAL.md](USER_MANUAL.md) | 1–2 小时 |
| 想改引擎、加功能 | 第 1–8 章 → 第 12 章扩展教程 | 3–7 天 |
| 想系统掌握 Vulkan 引擎 | 全书 + 第 14 章练习 + 源码精读 | 3–4 周 |

### 0.2 学习原则

1. **每一章都对应一个可验证的结果**：能编译、能运行、能截一张图、或能改一处行为。
2. **先看数据流，再看类名**：引擎不是“类集合”，而是“每帧谁读谁、谁写谁”。
3. **改一行，跑一次**：图形问题不要凭感觉改，至少跑起来看日志/截图。
4. **看日志定位模块**：日志有 `[Renderer] / [Shadow] / [Assimp] / [Skeleton] / [Jolt]` 等前缀。
5. **不要从 `EditorApp.cpp` 开始读**：它很长，是“装配 + UI 胶水”；先读数据结构和运行时主路径。

### 0.3 源码规模参考

| 模块 | 文件数（约） | 主要职责 |
|---|---:|---|
| `HXCore` | 24 | 平台、窗口、日志、配置、项目、资源库、数学 |
| `HXRHI` | 15 | Vulkan 实例/设备/交换链/缓冲/纹理/离屏/截图 |
| `HXRender` | 26 | 相机、网格、场景、前向渲染、CSM、2D、Spine、骨骼 |
| `HXRuntime` | 18 | 运行时装配、帧循环、Jolt 物理、视频/过场/触控/插件 |
| `HXEditor` | 11 | ImGui 编辑器、视口、Gizmo、资源导入、骨骼编辑器、打包 |

---

## 1. 先建立心智模型

### 1.1 六个模块

```text
┌──────────────────────────────────────────────────────────────┐
│ Application                                                  │
│ HXEditor (Win64 + ImGui)                                     │
│ HXRuntime (Win64 可执行文件)                                 │
│ Android glue (NativeActivity + ANativeWindow)                │
├──────────────────────────────────────────────────────────────┤
│ HXRuntime                                                    │
│ EngineContext：设备 + 交换链 + 渲染器 + 场景/资源 + 视频/触控 │
│ RuntimeApp：帧循环、输入、相机、物理、过场、动画、退出       │
├──────────────────────────────────────────────────────────────┤
│ HXRender                                                     │
│ Camera / Mesh / Model / Scene / SceneManager /               │
│ ForwardRenderer / SpriteRenderer / Spine / PostProcess       │
├──────────────────────────────────────────────────────────────┤
│ HXRHI                                                        │
│ VulkanContext / Swapchain / Buffer / Texture2D /             │
│ OffscreenTarget / Screenshot / Shader                        │
├──────────────────────────────────────────────────────────────┤
│ HXCore                                                       │
│ Math / Platform / Window / Input / Log / Config /            │
│ FileSystem / Project / AssetDatabase / Timer / Toolchain     │
└──────────────────────────────────────────────────────────────┘
```

### 1.2 一个对象如何变成屏幕像素

```mermaid
flowchart LR
    A[.hxproj] --> B[Project]
    B --> C[AssetDatabase]
    B --> D[SceneManager]
    D --> E[Scene.Entities]
    E --> F[Entity WorldMatrix]
    F --> G[ForwardRenderer]
    C --> H[图片/模型/视频/骨骼]
    H --> G
    G --> I[VkPipeline + DescriptorSet]
    I --> J[CommandBuffer]
    J --> K[Swapchain / OffscreenTarget]
    K --> L[ImGui 视口纹理 或 窗口]
```

关键点：

- **数据在 CPU，渲染在 GPU**：`Entity` 只是数据；`ForwardRenderer` 把数据上传/绑定/提交。
- **主循环不负责“画”**：Runtime 只推进时间和输入；`EngineContext::RenderFrame` 负责发起渲染。
- **编辑器先渲染到离屏纹理**：视口不是直接画到窗口，而是 `OffscreenTarget` → ImGui 采样。

### 1.3 所有权关系

- `EngineContext` 拥有 `Device / Swapchain / Renderer / Scenes / Project / Assets ...`。
- `RuntimeApp` 拥有 `EngineContext` 和一个 `PhysicsWorld`。
- `EditorApp` 拥有 `EngineContext`、`SkeletalEditor`、ImGui 状态与打包状态。
- `ForwardRenderer` 持有 GPU 资源、缓存和描述符；`Shutdown()` 必须按依赖逆序销毁。

> 学习时先问：**这个对象归谁？什么时候创建？什么时候销毁？**  
> 很多“退出崩溃/重开崩溃”都属于生命周期错误，而不是逻辑错误。

---

## 2. 构建与第一帧

### 2.1 环境

Windows：

- Visual Studio 2019/2022（C++ 桌面工作负载）
- CMake 3.22+
- Vulkan SDK（头文件、`vulkan-1.lib`、`glslc.exe`）
- Windows SDK

Android：

- Android SDK / NDK / Gradle / JDK（项目自带 Gradle Wrapper 配置）

### 2.2 构建

```powershell
# 配置
E:\cmake\bin\cmake.exe -S E:\AB\HXEngine\Editor\1.0.0 `
  -B E:\AB\HXEngine\Editor\1.0.0\Build\Windows2019

# 编辑器
E:\cmake\bin\cmake.exe --build E:\AB\HXEngine\Editor\1.0.0\Build\Windows2019 `
  --config Release --target HXEditor -- /m:1

# 运行时
E:\cmake\bin\cmake.exe --build E:\AB\HXEngine\Editor\1.0.0\Build\Windows2019 `
  --config Release --target HXRuntime -- /m:1
```

> 建议先用 `/m:1`。Jolt、Spine、ImGui、Assimp 同时编译时并行任务过多，某些机器会出现 `C1060` 编译器堆耗尽或 `mspdbcore.dll` 错误。

### 2.3 CMake 目标

```mermaid
flowchart TD
    Core[HXCore] --> RHI[HXRHI]
    RHI --> Spine[HXSpine]
    Spine --> Render[HXRender]
    Render --> RuntimeLib[HXRuntimeLib]
    Jolt[Jolt] --> RuntimeLib
    RuntimeLib --> RuntimeExe[HXRuntime.exe]
    RuntimeLib --> Editor[HXEditor.exe]
    ImGui[HXImGui] --> Editor
    Shader[HXShaders 生成头] --> Render
    Plugin[SamplePlugin.dll] --> Editor
```

重要选项：

- `HX_BUILD_EDITOR` / `HX_BUILD_RUNTIME`
- `HX_VULKAN_VERSION`：1.0–1.4 默认值
- `HX_ENABLE_VALIDATION`：CMake 选项，控制默认是否启用校验层（默认 OFF，可在配置/命令行再开）
- `HX_STATIC_CRT`：默认静态 CRT

### 2.4 启动链路

```text
main()
  → Platform::Init()
  → Log::Init()
  → EngineConfig::Load / ApplyCommandLine
  → Window::Create
  → RuntimeApp::Init
      → EngineContext::Init
          → VulkanContext::Init
          → Swapchain::Init
          → ForwardRenderer::Init
          → SceneManager::LoadOrCreate / CreateGameDefault
      → PhysicsWorld 构造 (Jolt 注册)
      → OnSceneChanged
  → loop:
      Window::PollEvents
      RuntimeApp::Frame
          → EngineContext::RenderFrame
      Device.BeginFrame / EndFrame
```

编辑器链路：

```text
main()
  → EditorApp::Init
      → EngineContext::Init
      → ImGui 初始化
      → LoadProject / 场景
  → loop:
      ImGui::NewFrame
      → 面板
      → 视口离屏渲染
      → ImGui::Render
      → 主交换链 UI RenderPass
```

---

## 3. HXCore：先把“地基”看清楚

### 3.1 Math.h：最容易影响渲染正确性的地方

- 矩阵是 **列主序**：`m[column * 4 + row]`，可直接喂 GLSL `mat4`。
- 右手坐标。
- 透视矩阵使用 Vulkan 的 **深度 0..1**，并翻转 Y。
- `Mat4::FromTRS` 的顺序：`T * Rz * Ry * Rx * S`。
- `TransformPoint` 带平移；`TransformDirection` 不带平移。
- 没有通用的 `Inverse()`；绑定矩阵的逆来自 Assimp 的 `mOffsetMatrix`，不要假设自己可以随便求逆。

学习练习：

```cpp
Mat4 m = Mat4::FromTRS({0, 1, 0}, {0, 90, 0}, {1, 1, 1});
Vec3 p = m.TransformPoint({0, 0, 1});
```

问自己：结果为什么是 X 方向？把 `m` 改成 `m * Mat4::Translation(...)` 和 `Mat4::Translation(...) * m`，比较哪个是“本地平移”。

### 3.2 Window / Input / Timer

- `Window` 封装 Win32 消息循环和 Android `ANativeWindow`。
- 输入状态由 `Input` 保存；编辑器主要用 ImGui IO，运行时用原始键鼠。
- `Timer` 用高精度时钟返回帧间隔；Runtime 用它算 `deltaSeconds`。

### 3.3 Log

```cpp
HX_LOG_INFO("普通日志");
HX_LOG_MODULE_INFO("Renderer", "帧 %u", frame);
```

- 日志同时写控制台、文件、`OutputDebugString`/logcat。
- 编辑器控制台通过 `Log::Snapshot()` 读取环形缓冲。
- 模块前缀是学习/调试的第一线索：先看前缀，再定位文件。

### 3.4 FileSystem / Config / Project

- 所有路径按 UTF-8 处理；Windows 下需要时转换成 UTF-16。
- `EngineConfig` 读 INI、命令行覆盖、保存。
- `Project` 管理 `main.hxproj`、根目录、图标、触控、输出目录。
- `AssetDatabase` 管理资源条目（图片/模型/视频/动画）和清单文件。

### 3.5 命令行

```text
--project <path>        指定项目
--scene N               启动场景
--demo                 演示模式
--frames N              运行 N 帧后退出
--screenshot <path>     截图（BMP）
--help                  打开帮助
--vulkan=1.2            目标 Vulkan
--import <path>         启动导入
--skeletal-editor       启动打开骨骼编辑器
--skeletal-import <path>启动导入骨骼模型
```

---

## 4. HXRHI：Vulkan 的“壳”

### 4.1 VulkanContext 做什么

`VulkanContext::Init()` 依次完成：

1. `vkCreateInstance`，`apiVersion` 取“配置目标”和“Loader 能力”的较小值；
2. 创建 Win32/Android Surface；
3. 枚举物理设备，选图形 + 呈现队列族，优先独立显卡；
4. 创建逻辑设备、队列和命令池；
5. 创建每帧数据：command buffer、imageAvailable、in-flight fence；
6. 为每个交换链图像创建 present semaphore。

`BeginFrame`：

```text
wait fence(frame)
reset fence
vkAcquireNextImageKHR → 等待 imageAvailable
reset command buffer
begin command buffer
```

`EndFrame`：

```text
end command buffer
vkQueueSubmit（等待 imageAvailable，signal renderFinished，signal fence）
vkQueuePresentKHR（等待 renderFinished）
frameIndex++
```

### 4.2 为什么有 2–3 个 in-flight frame

```text
Frame 0: GPU 在画
Frame 1: CPU 正在录制
Frame 2: CPU 准备下一帧
```

每帧都有独立的帧 UBO/描述符/命令缓冲，避免 CPU 覆盖 GPU 仍在使用的内容。对学习者的意义：

- **写入某帧的 UBO 时，必须用该帧的帧索引**；
- 不能把全局唯一 UBO 随便每帧覆盖；
- 多线程录制的命令缓冲也要按帧分池。

### 4.3 Swapchain

- 颜色格式优先 `B8G8R8A8_SRGB`；
- 深度格式优先 `D32_SFLOAT`；
- 两个经典 Render Pass：
  - Scene：颜色 + 深度；
  - UI：仅颜色（ImGui）。
- 每张交换链图像独立深度图与 Framebuffer。
- 窗口尺寸变化 → `Device.WaitIdle()` → 重建交换链；编辑器视口重建 `OffscreenTarget`。

### 4.4 Buffer / Texture2D / OffscreenTarget

- `Buffer` 目前统一 host-visible + coherent，适合当前规模（顶点/索引/UBO/截图）。
- `Texture2D` 负责图片、采样器、ImageView、DescriptorSet。
- `OffscreenTarget` 给编辑器视口：颜色 + 深度，颜色最终为 `SHADER_READ_ONLY_OPTIMAL`，给 ImGui 采样。
- `Screenshot`：把交换链图像复制到 host buffer，再写 BMP。

### 4.5 Vulkan 版本策略

- 请求 1.0–1.4，实际取设备可用版本；
- 只用经典 `VkRenderPass` + `VkFramebuffer`，不用 `vkCmdBeginRendering`；
- 只用 `VK_KHR_swapchain`，不依赖 timeline semaphore / dynamic rendering / synchronization2；
- GLSL 统一编译为 `vulkan1.0` SPIR-V。

> 这就是“同一套代码从 Vulkan 1.0 到 1.4 都能跑”的原因。

---

## 5. HXRender：核心渲染

### 5.1 Camera

- 编辑器轨道相机：Yaw / Pitch / Distance / Target；
- 运行时自由相机：`FreeEye / FreeTarget / FreeMove / FreeLook`；
- 透视矩阵用 Vulkan 0..1 深度 + Y 翻转；
- `OrthoHeight` 决定 2D 正交画布高度。

### 5.2 Mesh / Model

- `Mesh`：内置立方体（24 顶点/36 索引）、网格线、从顶点数组创建静态网格；
- `Model`：OBJ 文本加载 + `.hxmesh` 二进制缓存；
- `ModelVertex`：Position / Normal / UV；
- `.hxmesh` 写入 Magic / Version / 数量 / Bounds / 顶点 / 索引，避免运行时重复解析 OBJ；
- 网格上传全部走 host-visible buffer。

### 5.3 Scene / Entity

`Scene` 是运行时数据的中心：

| 数据 | 说明 |
|---|---|
| `Entities` | 实体数组，顺序即默认遍历顺序 |
| `Is2D` / `OrthoHeight` | 2D 正交模式 |
| `ViewCamera` | 游戏/编辑器相机 |
| `LightDirection` / `Ambient` | 方向光/环境光 |
| `PointLights[8]` | 点光源 |
| `Materials` | 场景材质资源池 |
| `PhysicsEnabled` / `Gravity` | 物理 |
| `Cutscenes` / `Animations` / `OpenVideo` | 过场、属性动画、开场视频 |
| `CustomShader*` | 场景级自定义片元着色器 |

`Entity` 的关键字段：

- 变换：`Position / RotationDegrees / Scale / Parent / CachedWorld`
- 渲染：`Color / Metallic / Roughness / Toon / ToonThreshold / ModelAsset / TextureAsset`
- 2D：`Layer / RectSize / Pivot / Interactable`
- 动画：`Spine* / Skeletal*`、`AutoRotate`
- 物理：`Physics / UseGravity / Collision / Capsule / ColliderSize / Velocity`
- 触发：`TargetScene / Portal / TriggerRadius / Cutscene`
- 父子：`UpdateWorldTransforms()` 递归 `parentWorld * local`。

> 引擎没有 ECS 的 component 数组。现在的小规模场景用 `std::vector<Entity>` 足够直观；如果要做大量实体，后面再评估 SoA/ECS。

### 5.4 FrameUniforms 与 Descriptor Set

当前网格管线使用 **3 个描述符集 + Push Constants**：

| 集合 | 绑定 | 内容 |
|---|---|---|
| Set 0 | binding 0 | `FrameUniforms`（UBO） |
| Set 1 | binding 0 | `sampler2D albedo` |
| Set 2 | binding 0 | `sampler2DArray shadowMap` |
| Push Constants | — | `Mat4 model + Vec4 color + Vec4 material` |

`FrameUniforms` 当前大小 **736 字节**（C++ 有 `static_assert`）：

```cpp
Mat4 ViewProjection;          // 64
Vec4 LightDirection;          // 16
Vec4 CameraPosition;          // 16
Vec4 AmbientTime;             // 16
Vec4 LightCount;              // 16
GpuLight Lights[8];           // 8 * 48 = 384
Mat4 LightSpace[3];           // 3 * 64 = 192
Vec4 CascadeSplits;           // 16
Vec4 ShadowParams;            // 16
```

Push Constants 为 **96 字节**：

```cpp
Mat4 Model;       // 64
Vec4 Color;       // 16
Vec4 Material;    // 16
```

> 学习重点：**C++ 结构和 GLSL 的 std140 偏移必须一一对应**。改字段顺序/类型后，先更新 `static_assert`，再刷新着色器并验证。  
> 当前 `mesh.vert` 只声明了它使用的前 3 个字段，而 `mesh.frag` 声明了完整 `FrameUniforms`；修改共享 UBO 时要同时检查顶点/片段两侧的声明与 std140 偏移。

### 5.5 渲染一帧

```mermaid
flowchart TD
    A[UpdateFrame: 相机 + 光照 + CSM 矩阵 + 帧 UBO] --> B[RenderShadowMap]
    B --> C[CSM 0/1/2 渲染到 D32 数组]
    C --> D[RenderScene]
    D --> E[网格/Unlit/Spine/Sprite 等]
    E --> F[UI / HUD / 视频 / 过场]
    F --> G[ImGui 或 交换链]
```

`EngineContext::RenderFrame` 顺序：

1. 设置场景相机 Aspect；
2. `Renderer.UpdateFrame(...)`；
3. `Renderer.RenderShadowMap(...)`；
4. 开始场景 RenderPass；
5. `Renderer.RenderScene(...)`；
6. 过场/视频/HUD；
7. 结束 RenderPass。

### 5.6 ForwardRenderer 的资源

`ForwardRenderer` 负责：

- Set 0/1/2 的布局与描述符池；
- 帧 UBO（按帧索引）；
- 纹理缓存与纹理描述符；
- 网格缓存、骨骼缓存、地形缓存；
- 主 Mesh/Unlit/Grid/Shadow Pipeline；
- 自定义场景着色器 Pipeline 缓存；
- CSM 资源与多线程 Secondary Command Buffer；
- `m_pipelineCache` 持久化 `Cache/pipeline.cache`；
- `LastDrawCalls()` 供统计面板显示。

销毁顺序很重要：先资产缓存 → Spine → 阴影/管线 → 描述符池/布局 → PipelineCache。  
错序会导致验证层报 `VUID-vkDestroyDevice-device-...` 或退出崩溃。

### 5.7 阴影 / CSM

- 方向光分成 3 个级联；
- 每级一张 2048×2048 深度层；
- 3 层合并为一个 D32 数组纹理（`sampler2DArray`）；
- 每级独立 `VkFramebuffer` / LightSpace；
- 相机距离与 `cascadeSplits` 选择级联；
- 着色器用 3×3 PCF；
- 阴影 Pass 使用 3 个 Secondary Command Buffer，在独立线程录制，主线程 `vkCmdExecuteCommands`。

学习点：

- 为什么用数组而不是 3 张独立纹理？（减少绑定切换，一个 `sampler2DArray` 完成）
- 为什么按帧分 CommandPool？（避免 GPU 仍在使用上一帧命令时被重置）
- 为什么先在主线程解析网格指针？（`GetMesh` 会修改 CPU 缓存，多线程不安全）

### 5.8 着色器与光照

网格片元着色器包含：

- 纹理采样；
- 多方向/点光源循环；
- CSM 选择与 PCF；
- Metallic/Roughness/Toon 参数；
- ACES Film + Gamma。

删除法线/切线等字段时要同步：

1. `Mesh.h` 的 `Vertex`；
2. `Shaders/mesh.vert` 输入 location；
3. `ForwardRenderer` 顶点布局；
4. 相机/模型上传；
5. 光照数学。

### 5.9 2D：SpriteRenderer / 后处理 / Spine

- **Sprite Batching**：`Shaders/sprite_batch.vert/frag`，预乘 Alpha；
- **2D 后处理**：`PostProcess`，全屏三角形，色差、Bloom、暗角、ACES/Gamma；
- **Spine 4.2**：内置 spine-cpp，`SpineInstance` 解析 atlas/skeleton，`SpineRenderer` 按 batch 绘制；
- **Scaling**：2D 实体用 `RectSize/Pivot` 做命中，Spine 用包围盒映射到屏幕矩形；
- **Layer**：2D 按 `Layer` 决定遮挡。

### 5.10 骨骼运行时与编辑器

- 运行时 `.hxskel`：烘焙的逐帧顶点（`SkeletalData`），不含骨骼；
- 编辑器 `SkeletalEditor`：独立可编辑文档，含骨骼/权重/三角面/关键帧；
- 导出：按 30 FPS 将当前编辑动画烘焙为 `.hxskel`。

详见 [SkeletalAnimationEditor.md](SkeletalAnimationEditor.md)。

---

## 6. 着色器系统：GLSL 是怎么进程序的

```text
Shaders/*.vert / *.frag
   │  glslc --target-env=vulkan1.0 -O
   ▼
Build/.../spv/*.spv
   │  cmake/CompileShaders.cmake 转十六进制
   ▼
generated/HXShaders.h
   │  inline const uint32_t kMeshVert[] ...
   ▼
ForwardRenderer::Init → vkCreateShaderModule
```

关键规则：

1. 增加/修改 `Shaders/` 后重新运行 CMake（或触发 `HXShaders` 目标）；
2. 着色器编译失败会在构建期直接失败；
3. `vulkan1.0` 目标环境保证低版本兼容；
4. 修改描述符绑定要同时改：
   - GLSL `layout(set=?, binding=?)`；
   - C++ descriptor set layout；
   - descriptor pool size；
   - `vkUpdateDescriptorSets`；
   - 管线布局 `setLayoutCount`。

练习：给 `mesh.frag` 加一个常量 `Exposure`（先不作为 uniform），改 `outColor`，观察亮度和 ACES 的变化；再把它变成 Set 0 UBO 字段，并跑通整条链路。

---

## 7. HXRuntime：运行时到底在做什么

### 7.1 EngineContext

`EngineContext::Init` 是装配点：

```text
Window → VulkanContext → Swapchain → ForwardRenderer
       → SpriteRenderer → SceneManager / Project / AssetDatabase
       → VideoPlayer / CutscenePlayer / TouchOverlay
```

它负责：

- `RenderFrame`：相机 Aspect、UBO、阴影、场景、过场/视频/HUD；
- `DrawHud`：十字准星/触控圆环/速度线等；
- `LoadProject`：项目、资源清单、场景；
- `RecreateSwapchain`：重建交换链，必要时重建渲染器。

### 7.2 RuntimeApp 帧循环

```text
PollEvents
  → 窗口尺寸变化 → RecreateSwapchain
  → Timer.Tick
  → UpdateGameCamera
      ├─ 自由相机 WASD/QE/Shift/右键
      ├─ 相机物理：Jolt CharacterVirtual
  → Scene.Update
  → HandleSceneInput（Tab/数字键）
  → HandlePortals / 触发器
  → HandleAnimations
  → PhysicsWorld.Update (Jolt)
  → Video/Cutscene 更新
  → Device.BeginFrame
  → EngineContext.RenderFrame
  → Device.EndFrame
```

### 7.3 输入与相机

- 运行时相机支持 `CameraControlled`、`CameraPhysics`；
- `CameraPhysics` 走 Jolt `CharacterVirtual`：胶囊、重力、跳跃、地面判定；
- `--frames`/`--screenshot` 是自动化测试钩子；
- 2D 场景的 `Is2D` 会切换正交与点击逻辑。

### 7.4 物理：Jolt

`PhysicsWorld` 的职责：

- `RegisterDefaultAllocator` / `Factory` / `RegisterTypes`；
- `TempAllocatorImpl` 与 `JobSystemThreadPool`；
- `PhysicsSystem::Init`；
- 动态/静态 Box、Capsule；
- `CharacterVirtual`；
- `Raycast`（NarrowPhaseQuery）；
- 每帧 `Update` 后同步 Entity Position。

> 一个踩过的坑：`TempAllocatorImpl` 和 `JobSystemThreadPool` 必须在 `RegisterDefaultAllocator()` 之后构造。把它们作为成员按声明顺序构造会在注册前访问 Jolt 分配器，表现为运行时启动即崩溃。当前代码把它们改成 `unique_ptr` 并在构造函数体内注册后创建。

学习练习：

1. 在一个场景里放两个动态方块，观察落地；
2. 把一个静态方块设为 `Collision=true, Physics=false`，让角色撞上去；
3. 在代码里调用 `PhysicsWorld::Raycast`，从相机向场景中心打一条射线并记录距离。

### 7.5 其他运行时模块

- `AnimationPlayer`：属性动画（位置/旋转/缩放）；
- `CutscenePlayer`：相机关键帧 + 视频 + 淡入淡出；
- `VideoPlayer`：视频帧上传/绘制；
- `TouchOverlay`：Android 虚拟摇杆；
- `PluginHost`：`Plugins/*.dll`，时间戳热重载；
- `ResourcePacks`：`main*.obb` 自动解压。

---

## 8. HXEditor：编辑器架构

### 8.1 EditorApp 的职责

- `Init`：窗口、ImGui、样式、Dock、字体；
- `Frame`：ImGui 面板 → 离屏渲染 → ImGui-Vulkan 提交；
- 面板：`DrawScenes / DrawHierarchy / DrawAssets / DrawInspector / DrawViewport / DrawConsole / DrawStats`；
- 编辑器状态：选中实体、Gizmo、Undo 快照、相机、资源缩略图；
- 资源导入：图片/模型/视频/2D动画；
- 打包：Windows、Android、资源包；
- 特殊编辑器：`SkeletalEditor`、过场、属性动画、Shader IDE、Toon 面板。

### 8.2 视口为什么不是“直接画到窗口”

```text
RenderSceneToViewport
  → 渲染到 m_viewport (OffscreenTarget)
  → 得到 VkImageView
  → ImGui_ImplVulkan_AddTexture
  → ImGui::Image(m_viewportTexture)
```

优势：

- 可缩放、可停靠；
- 视口纹理可以再经过 PostProcess；
- 四视口可各自渲染到独立 `OffscreenTarget`；
- 主窗口只需要 UI RenderPass。

注意：`RecreateViewport` 时必须等待 GPU 空闲并重建 Framebuffer/描述符。

### 8.3 选择与 Gizmo

- 3D：屏幕射线与实体包围盒/网格相交；
- 2D：`RectSize/Pivot/Interactable`；
- Spine：`ForwardRenderer::HitTestSpine` 的屏幕包围盒；
- Gizmo：世界轴投影到屏幕，根据屏幕方向计算拖拽；
- Undo/Redo：`PushUndo()` 保存整个场景列表快照，`Undo/Redo` 恢复。

### 8.4 导入链路

```text
图片 → ffmpeg/解码 → BMP（可选帧序列）
模型 → OBJ → .hxmesh；FBX/PMX/glTF → Assimp → .hxskel
视频 → ffmpeg → 帧序列/视频文件
骨骼编辑器 → Assimp → 可编辑文档 → .hxskeledit → 导出 .hxskel
```

导入错误先看 `[Assimp]`/资源面板消息；确认 `Tools/assimp/Assimp64.dll`。

### 8.5 打包

- 测试打包：时间戳目录，含运行时、配置、场景、脚本；
- 发行打包：MSI（WiX）；
- Android：Gradle APK；
- 资源包：`main*.obb`；
- 日志在输出目录 `Logs`。

---

## 9. 数据格式

| 文件 | 作用 | 关键点 |
|---|---|---|
| `.hxproj` | 项目配置 | 根目录、包名、图标、触控、工具链 |
| `.hxscene` | 场景 | 当前版本 **20**，二进制、版本迁移、边界检查 |
| `.hxskel` | 运行时骨骼 | 逐帧 `Vertex` + 索引 + FPS，无骨骼 |
| `.hxmesh` | 静态网格缓存 | OBJ 导入生成，Magic/Version/数量/Bounds/数据 |
| `.hxskeledit` | 骨骼编辑源文档 | 骨骼/权重/三角面/关键帧，文本格式 |
| `.hxanim` / `.hxcutscene` | 属性动画/过场 | 与场景/项目配套 |
| `AssetDatabase` 清单 | 资源索引 | 路径、类型、元数据 |

学习场景序列化时重点看：

- `SceneManager.cpp` 的 `kSceneVersion`；
- 写入顺序与读取顺序必须严格对应；
- 新字段一律 `if (version >= N)`；
- 数组/数量要做上限检查，防止损坏文件导致 OOM；
- 加载完成后 `UpdateWorldTransforms()`。

---

## 10. Android 侧

- `AndroidMain.cpp`：`android_native_app_glue` + NativeActivity；
- `APP_CMD_INIT_WINDOW`：用 `ANativeWindow` 初始化 Window / RuntimeApp；
- `APP_CMD_TERM_WINDOW`：逆序销毁；
- `APP_CMD_WINDOW_RESIZED`：标记下一帧重建交换链；
- `ALooper_pollOnce`：初始化前阻塞，之后 0 超时轮询；
- Android 默认 Vulkan 1.2，失败会降级并记录日志；
- 触控输入由 `TouchOverlay` 处理。

输出仅 **arm64-v8a**，构建通过 Gradle + NDK（`externalNativeBuild`）。

---

## 11. 调试与验证

### 11.1 日志

```text
[HXCore] / [Renderer] / [Shadow] / [Jolt] / [Assimp] / [Skeleton] / [Plugin]
```

找到第一条 ERROR 之前的上下文，而不是只看最后一条。

### 11.2 验证层

- CMake `-DHX_ENABLE_VALIDATION=ON`
- 或配置 `Validation=true`
- 观察同步、描述符、管线布局错误；
- 验证层报错常是“资源还没创建/已经销毁/布局不对”。

### 11.3 截图回归

```powershell
HXEditor.exe --project ... --frames 30 --screenshot out.bmp
HXRuntime.exe --demo --frames 60 --screenshot out.bmp
```

BMP 可以用 PowerShell `System.Drawing` 转 PNG 查看。

### 11.4 RenderDoc

- 先看 Frame 捕获里的 RenderPass 列表；
- 看绑定顺序：Pipeline → DescriptorSet → Vertex/Index → PushConstants → Draw；
- 检查描述符里 shadowMap 是否真的是 `sampler2DArray`；
- 检查 RenderPass 的 load/store op 是否把颜色留在可采样状态。

### 11.5 常见崩溃模式

| 现象 | 高概率原因 |
|---|---|
| 启动即崩 | Jolt 分配器初始化顺序、静态初始化、空资源 |
| 退出崩 | 销毁顺序、描述符池/管线/设备 |
| 视口黑 | OffscreenTarget 布局、ImGui 纹理描述符、相机 |
| 阴影错 | LightSpace、级联切分、深度布局、sampler2DArray |
| 模型不显示 | 资源路径、`.hxmesh`/`.hxskel` 版本、顶点布局 |
| 编辑器卡顿 | 大网格软件预览、重复创建管线/纹理 |

---

## 12. 扩展示范：从零加一个功能

### 12.1 新增一个着色器阶段/管线

以“线框管线”为例：

1. `Shaders/wire.vert/frag`；
2. 重新配置/编译，确认 `HXShaders.h` 出现 `kWireVert`；
3. `ForwardRenderer::BuildPipeline` 里用对应 SPIR-V 创建 `m_wirePipeline`；
4. 创建/复用 pipeline layout（描述符集/推送常量保持一致）；
5. `RenderScene` 中绑定并绘制；
6. `Shutdown` 销毁；
7. 用验证层跑一次。

### 12.2 新增一个场景字段

以“Entity 的 `CastShadow`”为例：

1. `Scene.h` 加字段；
2. `SceneManager.cpp` 增加 `kSceneVersion`（20→21）；
3. 写入/读取都加 `if (version >= 21)`；
4. `ForwardRenderer::RenderShadowMap` 中跳过 `!CastShadow`；
5. `EditorApp::DrawInspector` 加复选框；
6. 旧场景迁移测试；
7. 保存/重新加载验证。

### 12.3 新增一个 Jolt 能力

1. 在 `PhysicsWorld::Impl` 中创建 Jolt 对象；
2. 在 `Reset` 时从 Entity 创建刚体/约束；
3. 在 `Update` 中推进并同步；
4. 注意分配器/JobSystem 必须在 `RegisterDefaultAllocator` 之后；
5. 在 Runtime/Editor 里提供入口；
6. 失败时降级而不是崩溃。

### 12.4 新增一个编辑器面板

1. 新建独立类（如 `SkeletalEditor`）；
2. `EditorApp.h` 加成员；
3. `EditorApp::Frame` 调用 `Draw()`；
4. 菜单项打开；
5. 不把大段逻辑塞进 `EditorApp.cpp`。

---

## 13. 性能与架构取舍

当前策略是“可读、可移植优先”：

- 主机可见 buffer 统一上传，简单可靠；
- 经典 RenderPass 兼容 Vulkan 1.0–1.4；
- 前向渲染 + 少量光源；
- CSM 阴影；
- 资产缓存（纹理/网格/骨骼/地形/Spine）；
- Pipeline Cache 持久化；
- 2D 精灵批处理；
- 大型资源导入后转二进制；
- 多线程 CSM 录制。

后续可优化：

- staging buffer + device local 内存；
- 描述符池按需扩容；
- 纹理/网格异步加载；
- 实例化绘制；
- GPU 蒙皮；
- 更完整的 culling；
- 把导入放到独立 Worker 进程。

---

## 14. 学习路线（建议 30 天）

### 第 1 周：会用、会读

- 第 1 天：构建，运行 HelloCube，打开示例项目；
- 第 2 天：场景/层级/检查器/资源面板；
- 第 3 天：导入图片/模型/视频；
- 第 4 天：读 `MainWin32` → `RuntimeApp` → `EngineContext`；
- 第 5 天：读 `EngineContext::RenderFrame`；
- 第 6 天：读 `ForwardRenderer::RenderScene`；
- 第 7 天：读 `Scene`/`SceneManager`。

### 第 2 周：渲染

- VulkanContext 初始化与帧同步；
- Swapchain / RenderPass；
- Descriptor Set 0/1/2 与 Push Constants；
- Shader 编译链；
- CSM 与 PCF；
- 练习：加一个 UBO 字段/一个着色器输出。

### 第 3 周：编辑器与资源

- ImGui 视口、Dock、Gizmo、Undo；
- 资源导入链路；
- 骨骼编辑器；
- 打包流程；
- 练习：加一个检查器字段并保存/加载。

### 第 4 周：运行时与扩展

- Jolt 物理；
- CharacterVirtual；
- 动画/过场/视频；
- Android 入口；
- 练习：加一个 Jolt 射线/新触发行为/插件。

---

## 15. 能力自测

读完本手册，尝试不看代码回答：

1. `HXCore` / `HXRHI` / `HXRender` / `HXRuntime` / `HXEditor` 各负责什么？
2. 一帧从 `PollEvents` 到 `Present` 经过哪些步骤？
3. 为什么有 2–3 个 in-flight frame？帧 UBO 怎么选？
4. 网格着色器用到了哪些描述符集和 push constant？
5. CSM 的 3 个级联如何选择？阴影为什么用 `sampler2DArray`？
6. Editor 的视口为什么渲染到离屏纹理？
7. `.hxskel` 和 `.hxskeledit` 的区别？
8. Jolt 的 `TempAllocatorImpl` 为什么必须在注册分配器之后创建？
9. 加一个场景字段需要改哪 4 处？
10. 新管线创建/销毁要注意什么？

如果 8/10 能讲清楚，你已经可以在本引擎上独立做功能开发；再把第 12 章扩展教程各做一遍，就能熟练修改渲染和编辑器。

---

## 16. 源码阅读地图

推荐顺序：

```text
1. Source/HXCore/src/Platform.cpp
2. Source/HXCore/src/Window.cpp
3. Source/HXRuntime/src/MainWin32.cpp
4. Source/HXRuntime/src/RuntimeApp.cpp
5. Source/HXRuntime/src/EngineContext.cpp
6. Source/HXRHI/src/VulkanContext.cpp
7. Source/HXRHI/src/Swapchain.cpp
8. Source/HXRender/src/ForwardRenderer.cpp
9. Source/HXRender/src/SceneManager.cpp
10. Source/HXRender/src/Camera.cpp
11. Source/HXEditor/src/EditorApp.cpp
12. Source/HXEditor/src/SkeletalEditor.cpp
13. Source/HXRuntime/src/PhysicsWorld.cpp
14. Source/HXRuntime/src/PluginHost.cpp
```

关键函数定位：

| 想了解 | 打开 |
|---|---|
| Vulkan 初始化 | `HXRHI/src/VulkanContext.cpp: VulkanContext::Init` |
| 交换链/通道 | `HXRHI/src/Swapchain.cpp` |
| 帧开始/结束 | `VulkanContext::BeginFrame/EndFrame` |
| 场景渲染 | `HXRender/src/ForwardRenderer.cpp: RenderScene` |
| 阴影 | `ForwardRenderer::RenderShadowMap` |
| 帧 UBO | `ForwardRenderer::UpdateFrame` |
| 2D 批处理 | `HXRender/src/SpriteRenderer.cpp` |
| 后处理 | `HXRender/src/PostProcess.cpp` |
| 场景序列化 | `HXRender/src/SceneManager.cpp` |
| Jolt 物理 | `HXRuntime/src/PhysicsWorld.cpp` |
| 编辑器 UI | `HXEditor/src/EditorApp.cpp` |
| 骨骼编辑器 | `HXEditor/src/SkeletalEditor.cpp` |
| 插件热重载 | `HXRuntime/src/PluginHost.cpp` |

---

## 17. 术语表

- **Descriptor Set**：一组资源绑定（UBO/纹理/采样器）。
- **Push Constants**：随 draw 变化的小块常量，不经过 descriptor。
- **Render Pass**：定义附件格式、加载/存储行为、子通道。
- **Framebuffer**：RenderPass 附件的一次具体绑定。
- **In-flight frames**：CPU 录制与 GPU 执行重叠的帧数。
- **CSM**：级联阴影贴图（Cascaded Shadow Maps）。
- **PCF**：阴影比较的多次采样过滤。
- **LBS**：线性混合蒙皮（Linear Blend Skinning）。
- **CharacterVirtual**：Jolt 的虚拟角色控制器（不产生真实刚体）。
- **OffscreenTarget**：不在交换链上的离屏颜色/深度目标。
- **Pipeline Cache**：驱动帮忙缓存管线编译结果的数据块。
- **ImGui Docking**：可停靠的编辑器面板布局。

---

## 18. 最后：如何持续学习

1. 每读一个模块，画一张“谁拥有谁、谁调用谁”的图；
2. 每加一个字段，走完“数据 → 序列化 → 渲染/物理 → UI → 测试”；
3. 每次崩溃，先看“最后一条成功日志 + 模块前缀”；
4. 每次渲染异常，先查“布局/绑定/同步”三件事；
5. 每完成一个功能，补一条手册和一张截图，形成自己的知识库。

> **循序渐进，先让一帧正确，再让一帧好看，最后让一帧快。**
