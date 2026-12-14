# HXEngine

**HXEngine 1.0.0** 是一个纯 Vulkan 的 2D/3D 引擎框架，包含 Windows 编辑器、Windows 运行时和 Android NativeActivity 运行时。编辑器与运行时全部使用 C++20，不依赖 OpenGL、OpenGL ES 或 Direct3D。

> 仓库内只包含 **引擎源码、构建脚本、示例工程和第三方运行时**。
> 不包含测试用的 Shiroko 模型、贴图、Live2D 资源或任何商业游戏素材。
> `Samples/HelloCube` 是生成出来的最小 3D 示例，不依赖外部资源。

![编辑器](Docs/Images/editor.png)

![2D 图层](Docs/Images/2d.png)

![Hello Cube](Docs/Images/sample.png)

![地形 Heightmap](Docs/Images/terrain.png)

![骨骼动画编辑器](Docs/Images/skeletal-editor-simple.png)

![三角面直接建模](Docs/Images/skeletal-mesh-editor.png)

---

## 目录

- [1. 功能概览](#1-功能概览)
- [2. 环境要求](#2-环境要求)
- [3. Windows 编译](#3-windows-编译)
- [4. 运行](#4-运行)
- [5. 编辑器使用](#5-编辑器使用)
- [5.1 骨骼动画编辑器](Docs/SkeletalAnimationEditor.md)
- [5.2 完整使用说明书](Docs/USER_MANUAL.md)
- [5.3 学习手册](Docs/LEARNING_MANUAL.md)
- [6. 2D / 3D 与动画](#6-2d--3d-与动画)
- [7. 资源导入](#7-资源导入)
- [8. Android 编译](#8-android-编译)
- [9. 打包](#9-打包)
- [10. 目录结构](#10-目录结构)
- [11. 文件格式](#11-文件格式)
- [12. 常见问题](#12-常见问题)
- [13. 已知限制](#13-已知限制)
- [14. 第三方组件](#14-第三方组件)
- [15. 版权](#15-版权)

---

## 1. 功能概览

### 渲染

- 纯 Vulkan：`HXRHI` 直接封装 Vulkan 1.0–1.4 初始化、交换链、RenderPass、Pipeline、Buffer、Texture、OffscreenTarget。
- Win64 运行时可选 Vulkan 1.0 / 1.1 / 1.2 / 1.3 / 1.4；默认 1.2。
- Android 默认 Vulkan 1.2，设备不支持时降级并记录日志。
- 3D：网格、OBJ、骨骼模型、纹理、方向光、环境光、网格线、AABB 物理。
- 2D：正交画布、图片四边形、Layer 遮挡、GIF 帧序列、Spine 4.2 骨骼动画。
- HUD/Sprite 批次：屏幕空间精灵、触控摇杆、视频、过场淡入淡出。

### 编辑器

- 启动时选择 `*.hxproj`，或新建项目并手动选择项目根目录。
- 打开项目 = 打开 `<项目根目录>/main.hxproj`。
- 多场景：新建、删除、上下切换、顺序/点击/进入/自动切换。
- 场景检查器：2D 正交 / 3D 透视、光照、网格、重力、物理、摄像机。
- 对象检查器：位置、旋转、缩放、颜色、自动旋转、模型、贴图、Layer、物理、碰撞箱。
- 视口 Gizmo：W 移动、E 旋转、R 缩放；鼠标拖拽彩色轴。
- 鼠标捕获：视口工具栏或“视图 → 鼠标捕获”，ESC 释放；失焦/最小化自动释放。
- 资源面板：图片、模型、视频、2D 动画、GIF。
- 过场动画编辑器：摄像机关键帧、视频、淡入淡出、开场播放。
- 属性动画编辑器：位置/旋转/缩放关键帧、挂载目标、点击/进入/顺序触发、等待/打断。
- **骨骼动画编辑器**：简单页移动/旋转/拉伸关键帧；高级页骨骼增删/父子/改名/绑定/权重；独立的三角面选择与直接建模窗口；支持 FBX / MMD(PMX/PMD) / glTF / GLB / DAE 导入。
- 统一 **项目设置**：Android 包名、应用名、1920×1920 图标、触控、工具链、打包输出目录。
- 常驻控制台：时间戳、等级、过滤、自动滚动、复制全部；打包输出持久化。

### 运行时

- 游戏窗口、场景加载、自由摄像机、WASD/QE/Shift。
- 触发器：进入式、点击式、顺序式。
- 过场/视频：铺满、拉伸、完整显示。
- 物理：场景重力/自定义重力、每对象物理开关、重力开关、碰撞箱。
- Android 触控：左摇杆移动、右侧滑动视角、短按作为左键；摇杆位置/大小/透明度/灵敏度/Y 反转/屏幕方向可配置。
- 点击 2D 图片按钮可跳转场景或播放指定过场动画。

### 资源与打包

- 图片：PNG/JPG/JPEG/BMP/GIF/WebP/TGA；编辑器用 ffmpeg 转 BMP。
- 视频：MP4/MOV/AVI/MKV/WebM；ffmpeg 转 H.264 并抽帧。
- 模型：OBJ 直接导入；FBX/glTF/GLB/DAE/PMX/PMD 通过 Assimp 在导入期烘焙为 `.hxskel`，运行时不依赖 Assimp。
- OBJ 同时生成 `.hxmesh` 二进制缓存；骨骼编辑器文档使用 `.hxskeledit`。
- Android arm64 编辑器内置 Assimp 共享库；PMX 另有 Java 静态转换器。
- Spine 4.2：内置 spine-cpp 4.2，运行时真实播放骨骼动画。
- 资源包：`main1.obb`…`main*.obb`，每包默认 1GB，7z 低压缩；Windows 运行时启动时解压到 `Cache`。
- Windows：测试打包（时间戳文件夹）和发行打包（运行时 MSI）。
- Android：Gradle APK；安装版编辑器可用 `Tools/AndroidTemplate.zip` 无源码构建。

---

## 2. 环境要求

### 2.1 Windows

| 工具 | 推荐版本 | 用途 |
|---|---|---|
| Windows | Windows 10/11 x64 | 编辑器/运行时 |
| Visual Studio | VS2022（Desktop development with C++）或 VS2019 v142 | C++20 编译 |
| Windows SDK | 10.0.19041 或更新 | Win32 API |
| CMake | ≥ 3.22 | 工程生成 |
| Vulkan SDK | 1.2 或更新，推荐 1.4.x | Vulkan 头文件、`vulkan-1.lib`、`glslc.exe` |
| Git | 任意 | 克隆/版本管理 |

VS 安装时必须勾选：

- **使用 C++ 的桌面开发**
- **Windows 10/11 SDK**
- **MSVC v143 或 v142**

只安装 Visual Studio 本体而没有 C++ 工作负载，会在 CMake 配置或链接阶段失败。

### 2.2 Android（可选）

| 工具 | 推荐版本 | 用途 |
|---|---|---|
| JDK | 21（Temurin） | Gradle/AGP |
| Android SDK | API 34 | `platforms;android-34` |
| Android Build Tools | 34.0.0 | APK |
| Android NDK | r27c（27.2.12479018） | C++ 交叉编译 |
| Gradle | 8.7 | Android 构建 |
| adb | platform-tools | 安装/日志 |

`Tools/BuildAndroid.ps1` 会读取以下环境变量，也支持命令行参数覆盖：

```text
JAVA_HOME
ANDROID_HOME 或 ANDROID_SDK_ROOT
ANDROID_NDK_ROOT
```

### 2.3 打包/导入可选工具

| 工具 | 用途 |
|---|---|
| FFmpeg 6+ | 图片转 BMP、GIF 抽帧、视频 H.264/帧序列 |
| 7-Zip | `main*.obb` 生成与 Windows 运行时挂载 |
| WiX Toolset 3.14 | 运行时 MSI |
| Assimp DLL | FBX/glTF/GLB/DAE 导入 |

仓库包含：

- `Tools/assimp/Assimp64.dll`：编辑器导入模型时动态加载。
- `Tools/7z.exe`：资源包/运行时挂载。
- `Tools/AndroidTemplate.zip`：安装版 Android 构建模板。
- `Tools/DependencyInstaller`：Windows 依赖下载/安装向导。

FFmpeg 体积较大，**不放入 Git 仓库**。安装后把 `ffmpeg.exe` 路径填到编辑器工具链设置，或放到 `Tools/ffmpeg/bin/ffmpeg.exe`。

也可以使用 [依赖安装向导](Tools/DependencyInstaller/HXEngine-Dependencies.html) 或 Python 助手安装 VS/JDK/SDK/NDK/Gradle/WiX/7-Zip。

---

## 3. Windows 编译

### 3.1 获取源码

```powershell
git clone https://github.com/HXStudioShiroko/HXengine.git
cd HXengine
```

### 3.2 设置 Vulkan SDK

确认 Vulkan SDK 已安装，例如：

```powershell
$env:VULKAN_SDK = "C:\VulkanSDK\1.4.357.0"
```

CMake 会自动查找：

- `%VULKAN_SDK%`
- `C:/VulkanSDK/<version>`
- `find_package(Vulkan)`

需要 `glslc.exe`，CMake 在配置阶段会检查。

### 3.3 Visual Studio 2019（已验证）

```powershell
cmake -S . -B Build/Windows2019 `
  -G "Visual Studio 16 2019" -A x64 `
  "-DHX_VULKAN_VERSION=1.2"

cmake --build Build/Windows2019 --config Release `
  --target HXEditor HXRuntime -- /m
```

生成的程序：

```text
Build/Windows2019/bin/Release/HXEditor.exe
Build/Windows2019/bin/Release/HXRuntime.exe
```

### 3.4 Visual Studio 2022

```powershell
cmake -S . -B Build/Windows `
  -G "Visual Studio 17 2022" -A x64 `
  "-DHX_VULKAN_VERSION=1.2"

cmake --build Build/Windows --config Release `
  --target HXEditor HXRuntime -- /m
```

或使用预设：

```powershell
cmake --preset windows-vs2022
cmake --build --preset windows-vs2022-release
```

### 3.5 一键脚本

```powershell
powershell -ExecutionPolicy Bypass -File Tools/BuildWindows.ps1
```

脚本会自动：

1. 查找带 C++ 工作负载的 VS2022；
2. 没有则回退 VS2019；
3. 调用 CMake 配置；
4. 编译 `HXEditor` + `HXRuntime`；
5. 将配置复制到输出目录。

安装版编辑器没有源码时，脚本会回退到安装包内的预编译运行时，不再报 CMake 找不到 `CMakeLists.txt`。

### 3.6 编译选项

| CMake 变量 | 默认 | 说明 |
|---|---|---|
| `HX_VULKAN_VERSION` | `1.2` | 1.0 / 1.1 / 1.2 / 1.3 / 1.4 |
| `HX_BUILD_EDITOR` | ON | 是否构建 Win64 编辑器 |
| `HX_BUILD_RUNTIME` | ON | 是否构建 Win64 运行时 |
| `HX_STATIC_CRT` | ON | MSVC 运行库静态链接 |
| `HX_ENABLE_VALIDATION` | OFF | 默认开启 Vulkan Validation |

---

## 4. 运行

### 4.1 编辑器

```powershell
.\Build\Windows2019\bin\Release\HXEditor.exe
```

编辑器启动后：

1. 选择已有的 `*.hxproj`；
2. 或“新建项目”，手动选择项目根目录；
3. 项目文件必须位于 `<项目根目录>/main.hxproj`。

### 4.2 直接打开项目

```powershell
.\Build\Windows2019\bin\Release\HXEditor.exe `
  --project=".\Samples\HelloCube\main.hxproj"
```

### 4.3 运行时

```powershell
.\Build\Windows2019\bin\Release\HXRuntime.exe `
  --project=".\Samples\HelloCube\main.hxproj"
```

常用参数：

| 参数 | 说明 |
|---|---|
| `--project=<path>` | 打开项目 |
| `--scene=<index>` | 启动场景索引 |
| `--frames=<n>` | 运行 n 帧后退出（自动化/截图） |
| `--screenshot=<file.bmp>` | 保存截图 |
| `--width=1600 --height=900` | 窗口尺寸 |
| `--vulkan=1.0/1.1/1.2/1.3/1.4` | 目标 Vulkan |
| `--demo` | 演示场景 |
| `--fullscreen` | 全屏 |
| `--novsync` | 关闭垂直同步 |
| `--nohud` | 隐藏 HUD |
| `--help` | 帮助 |

示例：

```powershell
.\Build\Windows2019\bin\Release\HXRuntime.exe `
  --project=".\Samples\HelloCube\main.hxproj" `
  --frames=5 --screenshot=hello.bmp
```

---

## 5. 编辑器使用

### 5.1 项目

- **文件 → 新建项目**：选择根目录，生成 `main.hxproj`、`Config/`、`Assets/`。
- **文件 → 打开项目**：选择 `main.hxproj`。
- **文件 → 保存场景**：写入 `Config/Scenes.hxscene`。
- **项目 → 项目设置**：统一配置 Android 包名/应用名/图标、触控、工具链、打包输出目录。

### 5.2 场景

- 场景检查器可切换 **2D 场景（正交画布）** 或 **3D 场景**。
- 2D 画布高度控制正交相机可见高度。
- 3D 保留透视、模型、骨骼、物理和网格。
- 网格透明度、光照方向、环境光、重力均可编辑。

### 5.3 视口

| 操作 | 功能 |
|---|---|
| W / E / R | 移动 / 旋转 / 缩放 Gizmo |
| 鼠标右键拖拽 | 旋转视角 |
| 鼠标中键拖拽 | 平移 |
| 滚轮 | 缩放 |
| 工具栏“鼠标捕获” | 捕获鼠标，ESC 释放 |
| Delete | 删除选中对象 |

2D 场景下右键拖拽为平移，滚轮调整正交画布高度。

### 5.4 资源面板

顶部按钮：

- 导入图片（含 GIF）
- 导入模型（OBJ/FBX/glTF/GLB/DAE）
- 导入视频
- 导入 2D 动画（Spine/MOC3）

选中资源后可“加入当前场景”。

### 5.5 骨骼动画编辑器

菜单 **项目 → 骨骼动画编辑器**，或命令行：

```powershell
HXEditor.exe --skeletal-editor
HXEditor.exe --skeletal-mesh
HXEditor.exe --skeletal-advanced
HXEditor.exe --skeletal-import D:\character.pmx
```

- **简单动画**：移动 / 旋转 / 拉伸，时间轴关键帧，播放/循环。
- **高级 / 骨骼绑定**：增删骨骼、改名、改父级、绑定三角面、权重。
- **三角面 / 直接建模**：选择三角面、拖顶点、拆分为 3 个面、删除、翻转法线。
- **导入**：FBX / PMX / PMD / glTF / GLB / DAE / OBJ，依赖 `Tools/assimp/Assimp64.dll`。
- **保存**：`.hxskeledit`（可继续编辑）；工具栏“导出运行时 .hxskel...”按 30 FPS 烘焙逐帧格式。

完整图文手册：

- [骨骼动画编辑器手册](Docs/SkeletalAnimationEditor.md)
- [HXEngine 完整使用说明书](Docs/USER_MANUAL.md)
- [HXEngine 学习手册：从启动到修改渲染管线](Docs/LEARNING_MANUAL.md)

---

## 6. 2D / 3D 与动画

### 6.1 2D 图片

实体字段：

- `Position`：平面 X/Y 位置
- `Scale`：X/Y 非等比拉伸
- `Layer`：遮挡层级，越小越靠后
- `TextureAsset`：图片路径
- `TargetScene`：点击后跳转场景
- `Portal = Click`：点击式触发
- `Cutscene`：可选过场动画

运行时按图片矩形做 2D 点击命中，不再用 3D 准星。

### 6.2 GIF

导入 `.gif` 时：

1. ffmpeg 按 12 FPS 抽帧；
2. 帧保存到 `Assets/Images/<name>_frames/frame_%05d.bmp`；
3. 资产清单记录 `frames`、`fps`、`frameDir`；
4. 运行时按 `FrameTime` 循环播放；
5. 图片实体同样支持 Layer、缩放、点击、过场。

### 6.3 摄像机模式

场景检查器 → 摄像机：

- **旁观视角（自由飞行）**：原有 WASD/QE + 鼠标视角
- **受重力/碰撞（跳跃）**：
  - 摄像机重力
  - 跳跃速度
  - 摄像机身高
  - 摄像机半径
  - Space 跳跃
  - 只与启用了碰撞箱的静态对象碰撞
  - 地面 y=0

摄像机物理是轻量的玩家 AABB，适合第一/第三人称原型。

### 6.4 地形 Heightmap

- 编辑器菜单 **编辑 → 添加地形** 或层级 **+ 地形**
- 生成时先弹窗输入分辨率、宽度、深度、高度缩放
- 地形实体在检查器中仍可继续调整：
  - 分辨率（8–256 单元）
  - 宽度 / 深度
  - 高度缩放
  - 地形笔刷：抬高 / 压低 / 平滑
  - 笔刷半径、强度
- 视口中开启地形笔刷后，**按住左键拖动**直接雕刻高度
- 右键拖动仍可旋转编辑视角
- 地形网格按高度图实时重建，保存到场景文件
- 顶点法线按高度差重新计算，运行时同样渲染
- 示例：`Samples/Terrain`

### 6.5 Spine 4.2

支持：

- `.skel` + `.atlas`
- `.json` + `.atlas`
- 多图集页
- 骨骼动画、动画状态、循环、速度、播放/暂停
- 2D 位置/缩放/Layer
- 点击按钮、目标场景、过场

渲染细节：

- 图集 PNG 用 stb_image 解码
- 直通 Alpha 在 CPU 预乘
- 顶点色在 Shader 预乘
- Normal / Additive / Multiply / Screen 四种混合管线
- 图集使用 CLAMP_TO_EDGE 采样，减少黑边和相邻图集区域串色
- Windows / Android 均使用同一套 spine-cpp 4.2

> Spine Runtime 使用需要遵守 Esoteric Software 的 Spine Runtimes License。每个使用 Spine 资产的用户仍需自行拥有 Spine Editor 授权。许可证在 `Source/ThirdParty/spine-lite/LICENSE`。

### 6.6 Live2D MOC3

MOC3 支持导入、复制伴随文件、生成预览图，并作为 2D 背景/按钮参与 Layer 和点击跳转。

**当前不包含 MOC3 骨骼/表情实时播放**：MOC3 需要 Live2D Cubism Core 授权运行时。没有 Cubism Core 时，运行时不会把静态预览伪装成可播放动画。

### 6.7 属性动画

- 位置 / 旋转 / 缩放关键帧
- 挂载到场景对象
- 点击 / 进入 / 顺序触发
- 等待播放完成或直接打断
- 在运行时按时间插值

### 6.8 过场动画

- 摄像机 Eye/Target/FOV 关键帧
- 可选视频
- 视频铺满 / 拉伸 / 完整显示
- 淡入淡出
- 场景打开时自动播放
- 点击图片按钮时播放指定过场

### 6.9 自定义 GLSL 光影

- 菜单 **项目 → GLSL IDE - 场景着色器**
- 内置 `ImGuiColorTextEdit`：GLSL 语法高亮、行号、当前行、括号匹配、撤销/重做、复制/粘贴、Tab 缩进
- 工具栏：编译并应用、保存源码、重新载入、导入 `.frag/.glsl`、恢复模板、清除场景 Shader
- **编译失败不会一闪而过**：错误行在编辑器中红色标记，底部持续显示红色 `glslc` 错误面板
- **热重载**：编译成功后递增 `CustomShaderRevision`，ForwardRenderer 自动重建 Pipeline，无需重启
- 编译时调用 Vulkan SDK 的 `glslc.exe`，输出 `.spv`
- 运行时和 Android **不编译 GLSL**，只读取预编译 SPIR-V
- 应用到当前场景（场景级）
- 内置 mesh/sprite/grid/spine Shader 在 CMake 构建时已预编译
- 详细使用说明：[Docs/GLSL_IDE.md](Docs/GLSL_IDE.md)

快捷键：

| 快捷键 | 功能 |
|---|---|
| F7 | 编译并应用 |
| Ctrl+S | 保存；勾选“保存时编译”时直接编译 |
| Ctrl+Z / Ctrl+Y | 编辑器文本撤销/重做 |
| W / E / R | 视口移动/旋转/缩放 |
| F | 聚焦选中对象 |
| 右键 + WASD | 视口飞行，Shift 加速 |

着色器接口：

```glsl
layout(set = 0, binding = 0) uniform FrameUniforms {
    mat4 viewProjection;
    vec4 lightDirection;
    vec4 cameraPosition;
} frame;
layout(set = 1, binding = 0) uniform sampler2D albedo;

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vWorldPosition;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec2 vUV;
layout(location = 0) out vec4 outColor;
```

顶点 Shader 使用内置 mesh vertex；自定义片元必须保持上面的输入/输出布局。

### 6.9.1 编辑器交互（P1）

- **撤销/重做**：场景快照，`Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z`
- **层级多选**：`Ctrl+点击` 增减对象；检查器显示“多重编辑”，可批量偏移位置
- **检查器折叠**：物理/场景切换/动画/摄像机收进“高级”折叠区
- **资源搜索**：资源面板顶部按名称/路径过滤
- **资源右键**：资源管理器定位、复制路径、重命名、加入场景、删除
- **拖拽生成**：把资源拖到视口，自动加入当前场景
- **控制台**：普通/警告/错误分色，级别过滤、关键字过滤；双击日志自动在资源面板定位资源
- **布局保存**：ImGui dock 布局写入 `Config/editor_layout.ini`，下次启动恢复
- **新建项目模板**：3D 空白 / 2D 平台跳跃 / MMD 展示\n- **视口预览**：着色（Shaded）/ 纯色（Unlit），可快速检查贴图与顶点色\n- **2D 精灵批处理**：SpriteRenderer 按连续纹理合并 Draw Call，预乘 Alpha 避免描边黑边\n- **2D 后处理**：Chromatic Aberration / 伪 Bloom / Vignette，可一键关闭\n- **四视口**：主透视 + 前/左/顶辅助视口\n- **父子层级**：层级拖拽建立 Parent，缓存世界矩阵，渲染使用世界矩阵\n- **Global UBO 扩展**：ambientTime.rgb=环境光，w=运行时间\n- **视口飞行**：右键 + WASD/QE，速度随距离自适应；Shift 加速、Alt 减速\n- **F 聚焦**：平滑插值到选中对象；Alt+左键环绕、Alt+中键平移\n- **Gizmo**：X 切换 Global/Local；Ctrl 吸附 0.5 格 / 15°\n- **2D/3D**：视口工具栏一键切换正交/透视

### 6.9.2 稳定性与场景格式\n\n- `.hxscene` 当前格式版本 **20**，旧版本缺失字段自动补默认值\n- 场景实体新增 `Visible / InputEnabled / Parent / RectTransform` 字段\n- 大地形高度数据自动拆分为 `.terrain_s*_e*.bin`，场景文件只存引用\n- OBJ 导入同时生成 `.hxmesh` 二进制网格缓存，运行时不再解析 OBJ 文本\n- 模型导入在后台线程执行，10 秒超时提示，不阻塞编辑器主线程\n- 材质资源池：检查器可保存/复用材质参数\n- Vulkan Pipeline Cache 持久化到 `Cache/pipeline.cache`\n- Jolt Physics：刚体、静态碰撞、胶囊体、CharacterVirtual 角色、Raycast、JobSystem 多线程物理步进\n- 原生插件：`Plugins/*.dll`，导出 `HXPlugin_Update`，按文件时间戳热重载\n- 附带 `SamplePlugin`，加载日志已验证\n- 2D RectTransform/Pivot/Interactable 命中测试\n- 多光源：方向光 + 点光源（最多 8 光源）\n- 方向光 CSM 3 级联 Shadow Map + 3×3 PCF\n- 实体材质：Metallic / Roughness / Toon / ToonThreshold\n- 未处理异常写入 `Crash.log`，包含异常地址和 32 层调用栈\n- `CloseAssimp` 已改为 `FreeLibrary`，不再递归\n\n### 6.10 实时控制台

编辑器启动时会额外打开一个 Win32 控制台窗口：

- 实时输出 `HX_LOG_*`
- 打包/CMake/Gradle 工具输出逐行显示
- 显示正在编译的文件、Gradle 任务、资源包进度
- 完整日志同时写入 `HXEditor.log` 与 `Dist/Logs`

`RunProcess` 现在通过管道边执行边读取输出，不再等进程结束后一次性打印。
## 7. 资源导入

### 7.1 图片

| 格式 | 处理 |
|---|---|
| PNG/JPG/JPEG/WebP/TGA | ffmpeg 转 BMP |
| BMP | 直接复制 |
| GIF | ffmpeg 抽帧为 BMP 序列 |

### 7.2 模型

- OBJ：内置解析，支持整体缩放。
- FBX/glTF/GLB/DAE：Assimp 动态库导入。
- 静态模型使用 `PreTransformVertices`，避免节点变换丢失。
- 骨骼模型在导入期烘焙为 `.hxskel` 帧序列，运行时不依赖 Assimp。
- `.hxskel` 支持 v1/v2，v2 带子网格范围。

导入选项：

- 单位：米 / 厘米 / 英寸 / 毫米
- 是否应用整体缩放
- 缩放倍数
- 是否合并网格

### 7.3 视频

- ffmpeg 转 H.264
- 抽帧为 BMP
- 运行时按 FPS 播放
- 支持铺满、拉伸、完整显示

### 7.4 资源包

`Tools/BuildResourcePacks.ps1`：

- 按 `PackSizeMB`（默认 1024）分段
- 7z `-mx=1` 低压缩
- 单个文件超过 1GB 时独立成包，不截断
- Windows 运行时将 `main*.obb` 和 `7z.exe` 放到 `HXRuntime.exe` 同目录后自动解压挂载

---

## 8. Android 编译

### 8.1 设置环境变量

```powershell
$env:JAVA_HOME = "C:\Program Files\Eclipse Adoptium\jdk-21.0.11.10-hotspot"
$env:ANDROID_HOME = "C:\android-sdk"
$env:ANDROID_SDK_ROOT = $env:ANDROID_HOME
$env:ANDROID_NDK_ROOT = "C:\android-ndk-r27c"
```

需要：

```text
platforms;android-34
build-tools;34.0.0
platform-tools
```

Gradle 8.7 加入 PATH，或用 `-GradlePath` 指定。

### 8.2 构建

```powershell
powershell -ExecutionPolicy Bypass -File Tools/BuildAndroid.ps1 `
  -ProjectRoot ".\Samples\HelloCube" `
  -Jdk "$env:JAVA_HOME" `
  -AndroidSdk "$env:ANDROID_HOME" `
  -AndroidNdk "$env:ANDROID_NDK_ROOT" `
  -GradlePath "C:\gradle-8.7\bin\gradle.bat"
```

脚本会：

1. 读取 `main.hxproj` 的 `AndroidPackage`、`AndroidAppName`、`AndroidIcon`；
2. 修改 Gradle `applicationId`；
3. 修改 `AndroidManifest.xml` 的 label/icon/activity/屏幕方向；
4. 使用 ffmpeg 将图标转换为 `mipmap-xxxhdpi/ic_launcher.png`；
5. 调用 Gradle `assembleDebug`；
6. 复制 APK 到 `Dist/Android/`。

完整源码模式需要：

```text
CMakeLists.txt
Source/HXRuntime/Android/AndroidMain.cpp
Platform/Android/
```

安装版没有源码时自动使用 `Tools/AndroidTemplate.zip`。

### 8.3 安装/运行

```powershell
powershell -ExecutionPolicy Bypass -File Tools/BuildAndroid.ps1 `
  -ProjectRoot ".\Samples\HelloCube" -Install -Run
```

或：

```powershell
adb install -r .\Dist\Android\HXEngine-Android-debug.apk
adb shell am start -n com.hxengine.runtime/com.hxengine.runtime.HXActivity
adb logcat -s HXEngine:V
```

### 8.4 Android 触控

项目设置 → 触控：

- 摇杆中心 X/Y
- 摇杆半径
- 透明度
- 视角灵敏度
- 摇杆 Y 反转
- 屏幕方向：自动/横屏/竖屏/反向横屏/反向竖屏

### 8.5 Android 自举编辑器

独立项目：**https://github.com/HXStudioShiroko/HXengineEditorForAndroid**

---

## 9. 打包

### 9.1 测试打包

编辑器菜单 **打包 → 测试打包（时间戳文件夹）**，或：

```powershell
.\Build\Windows2019\bin\Release\HXEditor.exe `
  --project=".\Samples\HelloCube\main.hxproj" `
  --package-test
```

生成：

```text
Dist/运行时分发/HXEngine_运行时_测试_YYYYMMDD_HHMMSS/
```

可直接双击 `启动游戏.bat`。

### 9.2 发行打包（MSI）

需要 WiX Toolset 3.14。

编辑器菜单 **打包 → 发行打包（安装程序）**，或：

```powershell
.\Build\Windows2019\bin\Release\HXEditor.exe `
  --project=".\Samples\HelloCube\main.hxproj" `
  --package-release
```

生成：

```text
Dist/HXEngine-运行时-1.0.0-x64.msi
```

### 9.3 资源包

```powershell
powershell -ExecutionPolicy Bypass -File Tools/BuildResourcePacks.ps1 `
  -ProjectRoot ".\Samples\HelloCube"
```

### 9.4 编辑器安装程序

```powershell
powershell -ExecutionPolicy Bypass -File Tools/BuildInstaller.ps1
```

需要 WiX 3.14。

### 9.5 安装版 Windows 构建

安装版编辑器没有 `Source/` 和 `CMakeLists.txt`。点击 **打包 → 构建 Windows** 时：

- `Tools/BuildWindows.ps1` 检测到没有源码；
- 复制安装包内的预编译 `HXRuntime.exe` / `HXEditor.exe` / `Config` 到 `Build/Windows2019/bin/Release`；
- 返回成功，不再因 CMake 找不到工程而失败。

完整源码目录仍会正常调用 CMake 编译。

### 9.6 打包日志

每次打包写入：

```text
Dist/Logs/打包_YYYYMMDD_HHMMSS.log
```

包含命令、工具输出、退出码、生成路径。

---

## 10. 目录结构

```text
HXengine/
├─ CMakeLists.txt                 # 顶层 CMake
├─ CMakePresets.json              # VS2019/VS2022/Ninja/Android 预设
├─ cmake/CompileShaders.cmake     # GLSL -> SPIR-V -> HXShaders.h
├─ Shaders/
│  ├─ mesh.vert / mesh.frag       # 3D 网格
│  ├─ grid.vert / grid.frag       # 网格线
│  ├─ sprite.vert / sprite.frag   # 2D 精灵
│  └─ spine.vert / spine.frag     # Spine 三角形批次
├─ Source/
│  ├─ HXCore/                     # 平台、窗口、日志、项目、资源、工具链、进程
│  ├─ HXRHI/                       # Vulkan 设备、交换链、Buffer、Texture、Shader
│  ├─ HXRender/                    # 场景、相机、3D 网格、2D、Spine、骨骼
│  ├─ HXRuntime/                   # 运行时、视频、过场、属性动画、物理、触控
│  ├─ HXEditor/                    # 编辑器、ImGui、导入器、烘焙器
│  └─ ThirdParty/
│     ├─ imgui/                    # Dear ImGui
│     ├─ assimp/include/           # Assimp 头文件
│     ├─ spine/                    # spine-cpp 4.2
│     ├─ spine-lite/               # C API 绑定 + LICENSE
│     └─ stb/stb_image.h           # PNG/JPG 解码
├─ Platform/
│  └─ Android/
│     ├─ build.gradle
│     ├─ settings.gradle
│     └─ app/
│        ├─ build.gradle
│        └─ src/main/              # Manifest/Java/res
├─ Tools/
│  ├─ BuildWindows.ps1
│  ├─ BuildAndroid.ps1
│  ├─ BuildResourcePacks.ps1
│  ├─ Package.ps1
│  ├─ PackageRuntime.ps1
│  ├─ BuildInstaller.ps1
│  ├─ AndroidTemplate.zip
│  ├─ assimp/Assimp64.dll
│  ├─ 7z.exe
│  └─ DependencyInstaller/
├─ Installer/                      # WiX 3.14 工程
├─ Docs/                           # 文档与截图
├─ Samples/HelloCube/              # 无版权素材的最小示例
├─ Samples/Terrain/                # 高度图地形示例
└─ README.md
```

---

## 11. 文件格式

### 11.1 `main.hxproj`

文本键值：

```ini
Version=1
Name=Hello Cube
Scene=Config/Scenes.hxscene
Assets=Assets
PackPrefix=main
PackSizeMB=1024
AndroidPackage=com.hxengine.sample
AndroidAppName=Hello Cube
AndroidIcon=
```

### 11.2 `Config/Scenes.hxscene`

二进制：

- Magic `HXSN`
- 当前版本 **12**
- 兼容 v2–v12
- 小端序
- 场景、相机、光照、重力、过场、属性动画、实体、Layer、GIF、Spine、地形高度图、摄像机物理、自定义 Shader 字段

### 11.3 `Assets/assets.hxassets`

TSV：

```text
HXASSETS	1
image	图片名	Assets/Images/foo.bmp	
model	模型名	Assets/Models/foo.hxskel	texture=Assets/Images/foo.bmp
animation2d	Spine名	Assets/Images/preview.bmp	animation=spine;folder=...;atlas=...;skeleton=...;preview=...
```

### 11.4 `.hxskel`

- Magic/版本
- 顶点、索引、骨骼权重、帧序列、FPS
- v2 增加子网格范围
- 运行时不依赖 Assimp

---

## 12. 常见问题

### Q1. CMake 找不到 Vulkan / glslc

安装 Vulkan SDK，并设置：

```powershell
$env:VULKAN_SDK = "C:\VulkanSDK\1.4.357.0"
```

确认存在：

```text
%VULKAN_SDK%\Include\vulkan\vulkan.h
%VULKAN_SDK%\Lib\vulkan-1.lib
%VULKAN_SDK%\Bin\glslc.exe
```

### Q2. Visual Studio 2022 配置失败

打开 Visual Studio Installer，确认已安装：

- 使用 C++ 的桌面开发
- MSVC v143
- Windows 10/11 SDK

没有 C++ 工作负载时使用 VS2019：

```powershell
cmake --preset windows-vs2019
cmake --build --preset windows-vs2019-release
```

### Q3. Android 找不到 NDK

```powershell
$env:ANDROID_NDK_ROOT = "C:\android-ndk-r27c"
```

Gradle 需要 NDK 27.2.12479018；`Platform/Android/app/build.gradle` 不再硬编码本机 `E:\` 路径。

### Q4. Android Gradle 失败

检查：

```powershell
java -version
gradle -v
adb version
```

并确认：

- `ANDROID_HOME/platforms/android-34`
- `ANDROID_HOME/build-tools/34.0.0`
- `JAVA_HOME` 指向 JDK 21

构建日志：

```text
Build/AndroidBuild.log
```

### Q5. 模型导入失败

确认：

- `Tools/assimp/Assimp64.dll` 存在
- FBX/glTF 文件没有缺失贴图
- 导入单位设置正确

贴图在模型同目录或 GLB 内嵌；内嵌贴图会自动提取最大漫反射纹理。

### Q6. 视频/GIF 导入失败

配置 ffmpeg：

```text
项目设置 → 工具链 → FFmpeg
```

或放置：

```text
Tools/ffmpeg/bin/ffmpeg.exe
```

### Q7. Spine 黑边/光晕异常

当前实现：

- 图集预乘 Alpha
- CLAMP_TO_EDGE 采样
- Normal/Additive/Multiply/Screen 混合
- 顶点索引偏移修正

如果某个 Spine 资源仍有边缘串色，通常是图集本身没有 padding；建议在 Spine 导出时保留透明边距。

### Q8. MOC3 不动

MOC3 目前是预览背景/按钮，真正播放需要 Live2D Cubism Core 授权运行时，仓库不包含该专有库。

### Q9. Windows 安装版“构建 Windows”失败

安装版没有源码。`Tools/BuildWindows.ps1` 已加入预编译运行时回退；如果仍失败，查看：

```text
%LOCALAPPDATA%\HXEngine\Editor\1.0.0\HXEditor.log
Dist\Logs\
```

### Q10. 资源包过大

`BuildResourcePacks.ps1` 会把单文件超过分段大小的资源独立成 OBB，不截断。Windows 运行时从同目录 `main*.obb` 自动挂载。

---

## 13. 已知限制

- 纯 Vulkan 渲染，不支持 D3D/OpenGL 后端。
- 材质系统是基础方向光/环境光，尚未做 PBR/阴影贴图。
- 物理是轻量 AABB，不是完整刚体引擎。
- MMD PMX/PMD 目前通过 Assimp 导入几何/材质/贴图，VMD 动作、物理刚体/关节尚未接入。
- 自定义 GLSL 目前是场景级片元着色器；顶点着色器仍使用引擎内置 mesh vertex。
- MOC3 没有 Cubism Core 实时播放。
- Spine 支持基础骨骼动画、混合模式和多页图集；复杂裁剪蒙版/特殊混合组合尚未逐项回归。
- FBX 导入依赖 Assimp DLL，Windows 编辑器需要；Android 运行时不需要。
- FFmpeg/7-Zip/WiX 不随仓库提供（体积/许可原因），需按依赖向导安装。
- 示例项目只有 HelloCube，不包含任何商业游戏资产。

---

## 14. 第三方组件

| 组件 | 位置 | 许可证/说明 |
|---|---|---|
| Dear ImGui | `Source/ThirdParty/imgui` | MIT |
| stb_image | `Source/ThirdParty/stb/stb_image.h` | Public Domain / MIT |
| spine-cpp 4.2 | `Source/ThirdParty/spine` | Spine Runtimes License，见 `spine-lite/LICENSE` |
| Assimp 头文件 | `Source/ThirdParty/assimp/include` | Assimp BSD-3-Clause |
| Assimp DLL | `Tools/assimp/Assimp64.dll` | Assimp BSD-3-Clause |
| 7-Zip | `Tools/7z.exe` | GNU LGPL / 7-Zip License |
| Android 模板 | `Tools/AndroidTemplate.zip` | 本项目生成，含预编译 `libhxruntime.so` |
| Vulkan | 系统 SDK | Apache-2.0 / Khronos |
| FFmpeg | 外部安装，不随仓库 | LGPL/GPL，取决于构建 |
| WiX Toolset | 外部安装 | MS-RL |

Spine 资产使用必须遵守 Esoteric Software 的授权条款；本仓库只包含运行时，不包含 Spine Editor 或商业 Spine 资产。

---

## 15. 版权

```text
© 2026.11.02 HX Studio 保留所有权利 · 中国·北京 · 成立：2026.07.10
© 2026.7.10 MianTan High School Studio 保留所有权利 · 中国·北京 · 成立：2026.07.10
HX Studio
Beijing, China
Founded: July 10, 2026
Copyright: © November 2, 2026 HX Studio. All rights reserved.
```
