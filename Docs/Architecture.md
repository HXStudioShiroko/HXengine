# HXEngine 1.0.0 — 架构说明

> 本文是早期架构速览；部分数字（如 Push Constants 大小、材质/CSM/Jolt/骨骼编辑器）已随版本演进。  
> 系统学习与当前实现请优先阅读：[学习手册](LEARNING_MANUAL.md) 与 [完整使用说明书](USER_MANUAL.md)。

## 1. 设计目标

- **纯 Vulkan**：没有 OpenGL/OpenGL ES/D3D 后端，也没有 GLES 回退。
- **同一套 C++ 运行时**服务 Win64 与 Android；Editor 仅 Windows。
- **框架优先**：先把平台、RHI、渲染、编辑器外壳、打包链路打通，后续再填资源/材质/脚本。
- **版本可控**：同一份代码在 Vulkan 1.0–1.4 上都能跑；不使用 1.3 动态渲染等破坏低版本兼容的路径。
- **零运行时着色器依赖**：GLSL 在构建期编译为 SPIR-V 并嵌入二进制。

## 2. 分层

```
┌───────────────────────────────────────────────────────────────┐
│ Application                                                   │
│  HXEditor (Win64, ImGui)   HXRuntime (Win64)   Android glue   │
├───────────────────────────────────────────────────────────────┤
│ HXRuntime                                                     │
│  EngineContext：窗口 + 设备 + 交换链 + 渲染器 + 场景的统一装配 │
│  RuntimeApp：帧循环、Resize、截图、FPS                         │
├───────────────────────────────────────────────────────────────┤
│ HXRender                                                      │
│  Camera / Mesh / Scene / ForwardRenderer                      │
├───────────────────────────────────────────────────────────────┤
│ HXRHI                                                         │
│  VulkanContext（实例/设备/队列/帧同步）                        │
│  Swapchain / OffscreenTarget / Buffer / Shader / Screenshot   │
├───────────────────────────────────────────────────────────────┤
│ HXCore                                                        │
│  Platform / Window / Input / Log / Config / FileSystem / Math  │
└───────────────────────────────────────────────────────────────┘
```

### HXCore

| 文件 | 职责 |
|---|---|
| `Platform.*` | 可执行目录、动态库、时间、调试断点、Win32/Android 分支 |
| `Window.*` | Win32 窗口与消息循环；Android 侧包装 `ANativeWindow` |
| `Input.h` | 键鼠状态；Editor 实际使用 ImGui IO，Runtime 保留原始输入 |
| `Log.*` | 控制台/文件/`OutputDebugString`/logcat，附带内存环形缓冲供 Editor 控制台读取 |
| `Config.*` | INI 解析、命令行覆盖、保存；`VulkanVersion` 枚举与 API 版本换算 |
| `FileSystem.*` | UTF-8 路径、读写、Android assets 回退 |
| `Math.h` | Vec2/3/4、Mat4（列主序）、LookAt、Vulkan 0..1 深度透视 |
| `Timer.*` | 高精度帧计时 |

### HXRHI

`VulkanContext` 负责：

- 创建 Instance（`VkApplicationInfo::apiVersion` 来自配置，受 Loader 版本钳制）
- 创建 Win32/Android Surface
- 枚举物理设备，选择 **图形 + 呈现** 同一队列族，优先独显
- 创建 Device、队列、CommandPool
- 每帧：等待 fence → `vkAcquireNextImageKHR` → 重置并开始 CommandBuffer
- 提交：等待 imageAvailable → 信号 renderFinished → present
- 每交换链图像一个 renderFinished 信号量，避免 present 复用竞争
- 校验层与 `VK_EXT_debug_utils` 调试回调

`Swapchain` 负责：

- Surface 格式选择：优先 `B8G8R8A8_SRGB` + `SRGB_NONLINEAR`，其次 `R8G8B8A8_SRGB`、`B8G8R8A8_UNORM`
- 呈现模式：`VSync` 用 FIFO；关闭 VSync 时优先 MAILBOX/IMMEDIATE
- 深度格式：`D32_SFLOAT` → `D24_UNORM_S8_UINT` → `D16_UNORM`
- 经典 Render Pass：Scene（颜色 + 深度）和 UI（仅颜色，供 ImGui）
- 每张交换链图像独立深度图与 Framebuffer
- Android 上优先 `preTransform = IDENTITY`，解决横屏 Activity 在竖屏原生面板上被额外旋转 90° 的问题

`OffscreenTarget`：Editor 视口使用的颜色+深度目标，颜色最终布局为 `SHADER_READ_ONLY_OPTIMAL`，可直接被 ImGui 采样。

`Buffer`：目前统一 host-visible + coherent，几何/UBO 都是小数据，先保证简单可靠。

`Screenshot`：在帧命令缓冲里把交换链图像复制到 host buffer，提交并等待后写 32 位 BMP；不依赖外部图像库。

### HXRender

- `Camera`：轨道相机（Yaw/Pitch/Distance/Target），透视矩阵使用 Vulkan 0..1 深度并翻转 Y。
- `Mesh`：内置立方体（24 顶点/36 索引）和网格线（Line List）。
- `SpriteRenderer`：像素坐标 2D 批处理，正交投影，Alpha 混合，关闭深度测试。
- `Scene`：实体数组（名称、TRS、颜色、自动旋转）、相机、光照方向、环境光、网格高度/透明度。
- `SceneManager`：多场景容器、场景切换、触发器、自动顺序切换、场景文件读写。
- `ForwardRenderer`：
  - Descriptor Set 0：帧 UBO（ViewProjection、LightDirection、CameraPosition）
  - Push Constants：Model + Color（80 字节，低于 Vulkan 128 字节最小保证）
  - Mesh Pipeline：三角形、背面剔除、深度测试/写入、`frontFace = COUNTER_CLOCKWISE`
  - Grid Pipeline：Line List、无剔除、Alpha 混合、距离淡出
  - 所有管线用经典 Render Pass 创建，1.0–1.4 通用
- `SpriteRenderer`（2D 路径）：
  - 像素坐标（左上原点）正交矩阵，单位四边形
  - Push Constants：Projection + Rect + Color（96 字节）
  - 三角列表、无剔除、关闭深度测试/写入、Alpha 混合
  - 在 3D 之后绘制，用于准星 HUD；可直接扩展为精灵/UI 批处理

### HXRuntime

`EngineContext` 是引擎装配点：

```
Window → VulkanContext → Swapchain → ForwardRenderer → Scene
```

- `RecreateSwapchain(width,height)`：设备等待空闲 → 重建交换链；若颜色/深度格式变化则重建渲染器管线
- `RenderFrame(cb, imageIndex, extent)`：设置相机 Aspect → 开始 Scene Render Pass → 更新 UBO → 绘制实体与网格

`RuntimeApp`：Win64/Android 共用帧循环：

```
Consume window resize
Update scene(dt)
BeginFrame → RenderFrame → Record screenshot(可选) → EndFrame
present 失败 → 重建交换链
达到 --frames → 退出
```

Android 入口 `AndroidMain.cpp`：

- `android_native_app_glue` + `NativeActivity`
- `APP_CMD_INIT_WINDOW`：包装 `ANativeWindow`，以 Vulkan 1.2 初始化
- `APP_CMD_TERM_WINDOW`：销毁渲染器和窗口包装
- `APP_CMD_WINDOW_RESIZED`：更新 Window 尺寸，下一帧重建交换链
- `ALooper_pollOnce`：初始化前阻塞等待事件，初始化后 0 超时轮询并渲染

## 3. 场景系统

SceneManager 维护 `std::vector<Scene>` 与当前活动索引：

- 新建/删除/切换场景
- 编辑器默认创建“仅一个摄像机”的游戏场景；`--demo` 或菜单“新建演示场景”加载三场景演示
- 每个场景可配置 `CameraControlled`、`CameraMoveSpeed`、`CameraLookSensitivity`、`AutoAdvanceSeconds`
- 实体可配置 `TargetScene` + `TriggerRadius`：摄像机进入半径后切换到目标场景
- 运行时 `Tab` 切到下一个场景，数字键 1–9 跳到指定场景
- `AutoAdvanceSeconds > 0` 时按顺序自动切换
- 场景保存为 `Config/Scenes.hxscene`（内部二进制格式，带魔数/版本/边界校验）

场景切换后会重置场景计时器与 0.75 秒触发器冷却，避免新场景出生点立即再次触发。

摄像机有两个模式：

- 轨道模式：编辑器使用，围绕 Target 旋转/平移/缩放
- 自由模式：运行时使用，`FreeEye` + `FreeTarget`，支持 `FreeMove` / `FreeLook`

编辑器使用独立的 `m_editorCamera` 观察场景，不会覆盖游戏摄像机数据；检查器中的“游戏摄像机”才是打包后实际使用的相机。

## 4. 帧流程

### 3.1 Win64 Runtime

```
PollEvents
  └─ Window::ConsumeResized → RecreateSwapchain
Timer.Tick
  ├─ UpdateGameCamera（WASD / QE / 右键观察 / Shift）
  ├─ Scene.Update（自动旋转）
  ├─ HandleSceneInput（Tab / 数字键）
  └─ SceneManager.Update（自动切换 / 触发器）
Device.BeginFrame(swapchain)
  ├─ wait frame fence
  ├─ acquire image
  └─ begin command buffer
EngineContext.RenderFrame
  ├─ BeginSceneRenderPass(swapchain, image)
  ├─ Renderer.UpdateFrame(UBO)
  ├─ Draw entities (mesh pipeline, push constants)
  ├─ Draw grid (grid pipeline)
  ├─ Draw HUD (sprite pipeline, 2D overlay)
  └─ EndRenderPass
[screenshot: barrier → vkCmdCopyImageToBuffer → barrier]
Device.EndFrame
  ├─ submit (imageAvailable → renderFinished, fence)
  ├─ present (renderFinished)
  └─ advance frame index
```

### 3.2 Editor

```
ImGui NewFrame
  ├─ DockSpace
  ├─ Hierarchy / Inspector / Console / Stats
  ├─ Viewport 窗口
  │    ├─ 尺寸变化 → Device.WaitIdle → 重建 OffscreenTarget
  │    └─ ImGui::Image(viewport texture) + 相机交互
  └─ ImGui::Render
Device.BeginFrame(swapchain)
  ├─ RenderSceneToViewport（offline target，最终 SHADER_READ_ONLY）
  ├─ BeginUiRenderPass(swapchain)
  ├─ ImGui_ImplVulkan_RenderDrawData
  └─ EndRenderPass
Device.EndFrame
```

Editor 的 ImGui 管线绑定 `Swapchain::UiRenderPass()`。交换链重建时只要格式不变，Render Pass 对象会保留，ImGui 管线继续有效；格式变化属于极端情况，当前版本不做运行时重建（重启即可）。

### 3.3 Android

```
INIT_WINDOW → Window::Create(ANativeWindow) → RuntimeApp::Init
loop:
  ALooper_pollOnce(0) → 处理生命周期
  RuntimeApp::Frame()（同 Win64 Runtime 路径）
TERM_WINDOW → RuntimeApp::Shutdown → Window::Destroy
```

## 5. Vulkan 版本策略

### 4.1 请求与实际

- 配置/命令行给出 **目标版本**（`1.0`–`1.4`）
- `VulkanContext` 先与 **Loader 支持的实例版本** 取较小值
- 选定物理设备后再与 `VkPhysicalDeviceProperties::apiVersion` 取较小值
- 若发生降级，日志输出 WARN；Editor 同时显示“目标版本”和“实际 API”

### 4.2 兼容性做法

- 所有渲染走 **VkRenderPass + VkFramebuffer**（1.0 起可用），不使用 `vkCmdBeginRendering`
- 只启用 `VK_KHR_swapchain`，不依赖 timeline semaphore、dynamic rendering、synchronization2
- 着色器统一编译为 **SPIR-V 1.0 / `--target-env=vulkan1.0`**
- 帧同步使用二元信号量 + fence
- 因此 Win64 的 1.0–1.4 与 Android 的 1.2 共用同一套管线代码

### 4.3 版本入口

| 场景 | 入口 |
|---|---|
| Runtime | `--vulkan=1.3` 或 `Config\HXEngine.ini` |
| Editor | 菜单“引擎 → Vulkan API 版本”写回配置，重启生效 |
| Android | `HX_VULKAN_VERSION`（Gradle 默认 1.2）决定编译期默认，运行时仍会按设备能力降级 |
| CMake | `-DHX_VULKAN_VERSION=1.0..1.4` 只影响默认值，不影响运行时能力 |

## 6. 着色器与管线

- 源文件：`Shaders/mesh.vert/frag`、`Shaders/grid.vert/frag`
- `cmake/CompileShaders.cmake`：
  1. 遍历 shader
  2. 调用 `glslc --target-env=vulkan1.0 -O`
  3. 读取 `.spv` 十六进制
  4. 生成 `hx::shaders::kMeshVert[]` 等数组与 `k...Size`
- `HXRender` 依赖自定义目标 `HXShaders`，保证编译前生成头文件
- 管线布局：
  - Set 0, Binding 0：`FrameUniforms`（mat4 + vec4 + vec4 = 96 B）
  - Push Constants：`mat4 model + vec4 color` = 80 B

## 7. Editor 设计

- **Docking**：`ImGuiConfigFlags_DockingEnable`，左侧上方“场景”、下方“层级”，右侧“检查器/统计”，下方“控制台”，中间“视口”
- **中文字体**：优先 `C:/Windows/Fonts/msyh.ttc`，使用 `GetGlyphRangesChineseFull()`；失败回退默认字体
- **视口**：场景先渲染到 `OffscreenTarget`，再通过 `ImGui_ImplVulkan_AddTexture` 注册为 ImGui 纹理；视口缩放时等待设备空闲后重建目标与描述符
- **交互**：视口内右键拖拽旋转、中键平移、滚轮缩放；左键点击选择实体
- **Gizmo**：世界轴投影到屏幕，W 移动 / E 旋转 / R 缩放；拖拽修改位置、旋转或缩放
- **场景面板**：新建/删除/切换场景，编辑场景名称、摄像机行为参数、自动切换
- **层级/检查器**：实体增删、TRS、颜色、自动旋转、触发器目标/半径、光照、网格、游戏摄像机
- **帮助**：引擎介绍 + 使用说明书 + 版权声明；关于窗口同样带版权
- **打包**：测试打包生成时间戳文件夹，发行打包调用 `Tools\PackageRuntime.ps1` 生成运行时 MSI
- **控制台**：读取 `Log::Snapshot()` 环形缓冲；中文日志
- **统计**：帧率、帧时间、显卡、目标/实际 Vulkan、交换链尺寸、视口、场景、Draw Call、并行帧
- **测试钩子**：`--frames=N --screenshot=path`、`--demo`、`--help`、`--package-test`、`--package-release`

## 8. Android 打包

- Gradle 8.7 + AGP 8.5.2 + JDK 21 + compileSdk 34 + ndkVersion 27.2.12479018
- `externalNativeBuild` 直接复用根 `CMakeLists.txt`
- 构建 `libhxruntime.so`：
  - `HXRuntimeLib` + `HXRender` + `HXRHI` + `HXCore`
  - `android_native_app_glue.c`
  - 链接 `android`、`log`、`vulkan`
  - `-u ANativeActivity_onCreate` 保证 NativeActivity 入口不被裁掉
- Manifest 使用 `android.app.NativeActivity`、`android:hasCode="false"`、`lib_name=hxruntime`
- ABI：`arm64-v8a`、`x86_64`
- `preTransform = IDENTITY`（若支持）解决 MuMu 横屏旋转问题

## 9. 项目、资源与动画

- **Project**：`main.hxproj` 记录名称、场景路径、资源根、资源包前缀/分段大小；Editor 通过项目根目录解析所有资源。
- **AssetDatabase**：`Assets/assets.hxassets` 是 tab 分隔清单；图片统一转 BMP，OBJ 直接读取，FBX/glTF/GLB/DAE 在导入期经 Assimp 烘焙为 `.hxskel` 帧序列。
- **骨骼动画**：导入时 CPU 蒙皮（最多 4 权重），写成 `HXS K` 帧格式；运行时按时间选择帧并更新动态顶点缓冲，不依赖 Assimp 或平台编解码器。
- **属性动画**：`AnimationClip` 的位置/旋转/缩放关键帧；`AnimationPlayer` 支持等待/打断和挂载目标。
- **触发**：传送门和动画都支持进入/点击/顺序三种触发；点击使用准星射线，进入使用半径，顺序使用场景时间。
- **资源包**：`BuildResourcePacks.ps1` 按 1GB 分组，7z `-mx=1`；Windows 运行时用内置 7z 解压到 `Cache/` 后挂载，Android 通过 APK assets 读取项目。

## 10. 运行时打包

- **测试打包**：编辑器 C++ 直接复制 `HXRuntime.exe`、`Config`、`README`、`Docs` 到
  `Dist\运行时分发\HXEngine_运行时_测试_yyyyMMdd_HHmmss`，并生成 `启动游戏.bat` 与 `打包说明.txt`。
- **发行打包**：调用 `Tools\PackageRuntime.ps1 -Mode Release`，由 WiX 生成
  `Dist\HXEngine-运行时-1.0.0-x64.msi`；找不到场景文件时不打包场景，运行时会回退到“仅摄像机”的默认场景。
- **编辑器安装程序**：`Tools\BuildInstaller.ps1` 生成
  `Dist\HXEngine-编辑器-1.0.0-x64.msi`，包含编辑器、运行时、Config、README、Docs。
- 两套 MSI 都是 per-user 安装，中文界面，创建开始菜单/桌面快捷方式，并注册卸载项。

## 11. 扩展点（下一步）

| 方向 | 建议接入点 |
|---|---|
| 2D 精灵/UI | `SpriteRenderer` 已提供正交像素坐标路径；下一步加纹理图集、批处理、九宫格 |
| 资源导入 | `HXCore/FileSystem` + 新 `HXAsset` 模块；先支持 glTF/OBJ |
| 材质 | `ForwardRenderer` 的 descriptor set 1 + 纹理数组；或独立 `MaterialSystem` |
| Render Graph | 在 `HXRender` 增加 `RenderGraph`，把 Scene/UI/后处理声明为 pass |
| 阴影/后处理 | 新增 RenderPass 与全屏三角形管线；注意继续兼容 1.0 |
| 序列化 | 内部二进制 `Scenes.hxscene` 已可用；后续加 JSON/文本格式与版本迁移 || 脚本 | 预留 `ScriptComponent`，后续接 Lua/C#/AngelScript |
| 移动端输入 | Android `AInputEvent` → `InputState`，相机触摸手势 |
| 内存分配 | 用 staging buffer + 自研 allocator/VMA 替换 host-visible 资源 |
| 编辑器扩展 | 把 Editor 面板拆成 `IEditorPanel`，加入撤销栈、资产浏览器、多选 |

## 12. 已知技术债

- 资源分配是“每个资源一次 `vkAllocateMemory`”，没有 suballocation；资源数量大时需要分配器。
- Editor 只在交换链格式变化时不做 ImGui 后端重建；正常 resize 不受影响。
- Android 的 `preTransform` 只处理了 `IDENTITY` 支持的情况；若设备既不支持 IDENTITY 又强制 ROTATE_90/270，需要增加投影旋转回退。
- 没有 UI 缩放/DPI 自适应；Windows 高 DPI 下依赖 ImGui 的 DPI 感知，未做字体缩放。
- 没有场景序列化与资源热重载；`Scene::CreateDefault()` 为内置演示。
- 没有单元测试框架；目前用 `--frames + --screenshot` 做冒烟测试。
