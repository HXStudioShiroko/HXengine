# HXEngine 1.0.0 使用说明书

> **读完能到什么程度？**  
> 你可以独立打开项目、搭场景、导入模型/图片/视频、做 2D/3D 动画、使用 Spine、配置物理、使用骨骼动画编辑器与三角面建模、构建 Windows/Android 运行时并打包。  
> 出现常见错误时，也能根据日志定位到具体模块。

- [1. 快速开始](#1-快速开始)
- [2. 界面总览](#2-界面总览)
- [3. 项目与场景](#3-项目与场景)
- [4. 视口与 Gizmo](#4-视口与-gizmo)
- [5. 资源导入](#5-资源导入)
- [6. 材质、光照与阴影](#6-材质光照与阴影)
- [7. 2D / Spine / UI](#7-2d--spine--ui)
- [8. 骨骼动画编辑器](#8-骨骼动画编辑器)
- [9. 三角面建模](#9-三角面建模)
- [10. 物理 Jolt](#10-物理-jolt)
- [11. 过场 / 属性动画 / 视频](#11-过场--属性动画--视频)
- [12. 打包 Windows 与 Android](#12-打包-windows-与-android)
- [13. 日志与故障排查](#13-日志与故障排查)
- [14. 文件格式](#14-文件格式)
- [15. 架构与扩展](#15-架构与扩展)
- [16. 已知限制](#16-已知限制)

---

## 1. 快速开始

### 1.1 构建

```powershell
E:\cmake\bin\cmake.exe -S E:\AB\HXEngine\Editor\1.0.0 -B E:\AB\HXEngine\Editor\1.0.0\Build\Windows2019
E:\cmake\bin\cmake.exe --build E:\AB\HXEngine\Editor\1.0.0\Build\Windows2019 --config Release --target HXEditor -- /m:1
E:\cmake\bin\cmake.exe --build E:\AB\HXEngine\Editor\1.0.0\Build\Windows2019 --config Release --target HXRuntime -- /m:1
```

> 首次构建 Jolt、Spine、Assimp 相关目标较慢；并行构建过大可能触发 `C1060`，建议 `/m:1`。

### 1.2 启动

```powershell
Build\Windows2019\bin\Release\HXEditor.exe
```

首次启动会弹出项目选择：

- 打开 `.hxproj`
- 选择项目根目录（含 `main.hxproj`）
- 新建项目

也可以直接：

```powershell
HXEditor.exe --project Build\HelloCube\main.hxproj
```

### 1.3 新功能快速入口

| 功能 | 入口 |
|---|---|
| 骨骼动画编辑器 | 项目 → 骨骼动画编辑器 |
| 三角面 / 建模 | 骨骼编辑器工具栏 → 三角面 / 建模 |
| 命令行打开骨骼编辑器 | `--skeletal-editor` |
| 命令行打开三角面窗口 | `--skeletal-mesh` |
| 启动导入骨骼模型 | `--skeletal-import <fbx/pmx/gltf>` |
| 帮助手册 | 帮助 → 使用说明书 / `Docs/USER_MANUAL.md` |

---

## 2. 界面总览

![编辑器](Images/editor.png)

默认布局：

```text
┌──────────────────────────────────────────────────────────────┐
│ 菜单栏：文件 项目 编辑 视图 引擎 打包 帮助                    │
├────────────┬──────────────────────────────┬──────────────────┤
│ 场景       │ 视口（3D / 2D / 四视口）       │ 检查器 / 统计     │
│ 层级       │                              │                  │
├────────────┴──────────────────────────────┴──────────────────┤
│ 资源面板                                                     │
├──────────────────────────────────────────────────────────────┤
│ 控制台：时间戳 / 等级 / 过滤 / 自动滚动 / 复制               │
└──────────────────────────────────────────────────────────────┘
```

- **场景**：多场景列表；新建/删除/切换/自动切换时间。
- **层级**：当前场景实体树，支持父子关系。
- **视口**：渲染场景、Gizmo、地形笔刷、四视口。
- **检查器**：选中实体的变换、模型、材质、物理、动画触发。
- **统计**：FPS、帧时间、显卡、Vulkan 版本、绘制调用。
- **控制台**：`[模块]` 前缀日志，支持过滤和复制。
- **资源**：图片、模型、视频、2D 动画；列表/网格缩略图。

布局可重置：**视图 → 重置布局**。

---

## 3. 项目与场景

### 3.1 项目

项目根目录结构：

```text
MyProject/
├─ main.hxproj
├─ Config/
│  ├─ Scenes.hxscene
│  └─ ...
├─ Assets/
│  ├─ Images/
│  ├─ Models/
│  └─ Video/
└─ Plugins/
```

- `main.hxproj` 保存项目名、包名、图标、触控、工具链等。
- 资源清单在 `Assets` 下维护；资源路径是相对项目根目录的。
- 项目选择窗口支持新建模板。

### 3.2 场景

- **文件 → 新建游戏场景（仅摄像机）**：最小游戏场景。
- **文件 → 新建演示场景**：生成演示内容。
- **文件 → 保存场景**：写入 `Config/Scenes.hxscene`。
- 场景切换：层级/场景面板点击；运行时 Tab/数字键；传送门。

场景检查器可设置：

- 2D 正交 / 3D 透视
- 光照方向、环境光
- 网格显示、物理、重力
- 摄像机自由移动、速度、灵敏度
- 自动切换秒数
- 开场视频 / 过场

### 3.3 父子关系

层级右键实体：

- 设为父级 / 解除父子关系；
- 父级变换会影响子级世界矩阵；
- 保存时写 `Parent`，加载后递归重算世界变换。

---

## 4. 视口与 Gizmo

| 操作 | 行为 |
|---|---|
| 左键点击 | 选择实体（3D 射线 / 2D RectTransform 命中 / Spine 包围盒） |
| 右键拖拽 | 旋转视角 |
| 中键拖拽 | 平移视角 |
| 滚轮 | 缩放 |
| W | 移动 Gizmo |
| E | 旋转 Gizmo |
| R | 缩放 Gizmo |
| Delete | 删除选中 |
| 鼠标捕获 | ESC 释放 |
| 四视口 | 主透视 + 前/左/顶辅助 |

Gizmo 工具栏：

- **Local / World**：局部/世界轴；
- **吸附**：按网格步进；
- **Post FX**：2D/3D 后处理；
- **四视口**：辅助视角；
- **重置相机**。

2D 模式下：

- 图片按 Layer 遮挡；
- RectTransform 的 Size/Pivot 参与命中；
- Spine 使用包围盒命中；
- 可切换像素参考分辨率。

---

## 5. 资源导入

### 5.1 图片

支持 PNG/JPG/JPEG/BMP/GIF/WebP/TGA。

- 编辑器内部转 BMP，便于 Vulkan 采样；
- 资源 Grid 视图显示缩略图；
- 拖拽图片到场景/层级可加入场景；
- 2D 实体可设置贴图、颜色、Layer、RectTransform。

### 5.2 模型

| 格式 | 处理 |
|---|---|
| `.obj` | 文本解析，导入时生成 `.hxmesh` 二进制缓存 |
| `.fbx` / `.gltf` / `.glb` / `.dae` | Assimp 烘焙为 `.hxskel` |
| `.pmx` / `.pmd` | Assimp 烘焙为 `.hxskel`（取决于 Assimp 构建） |

模型导入流程：

1. 资源面板 → 导入模型；
2. 选择单位（米/厘米/英寸/毫米）与缩放；
3. 选择是否合并网格；
4. 导入后加入场景。

导入是后台线程，超过 10 秒会提示超时，编辑器不阻塞（任务可能继续）。

### 5.3 视频

MP4/MOV/AVI/MKV/WebM → ffmpeg 转 H.264 并抽帧；可设置场景开场视频或过场。

### 5.4 资源命名

- 资源名默认取文件名（不含扩展名）；
- 重名会自动加后缀；
- 重命名会移动/复制文件并更新清单；
- 删除资源会从清单移除并删除文件。

> 不要手动移动 `Assets` 下文件后不更新清单；通过资源面板操作最稳。

---

## 6. 材质、光照与阴影

### 6.1 材质

实体检查器：

- 颜色
- Metallic / Roughness
- Toon / ToonThreshold
- 材质资源下拉
- “保存当前材质为资源”

材质资源保存在场景中，随 `.hxscene` 序列化；可以复用参数。

### 6.2 光照

- 场景环境光 / 方向光
- 点光源（最多 8 个）
- Toon 着色阈值/硬边

### 6.3 阴影

- 方向光 3 级联 CSM
- D32 深度数组
- 每级独立 Framebuffer
- 3×3 PCF
- Depth Bias
- 按相机距离选择级联

阴影 Pass 使用 **多线程 Secondary Command Buffer** 录制；每个级联一个线程。

> 如果阴影没有出现：确认方向光强度、模型接收阴影、Shadow 资源创建日志；查看控制台 `[Shadow]` 警告。

---

## 7. 2D / Spine / UI

### 7.1 2D

- 场景切到 2D 正交画布；
- 图片实体使用像素/世界坐标；
- 支持非等比拉伸、旋转、Layer；
- RectTransform：Size/Pivot/Interactable；
- 2D 后处理：色差、Bloom、暗角、ACES/Gamma。

### 7.2 Spine

- 内置 spine-cpp 4.2；
- 导入 Spine 资源（atlas/skeleton/json）；
- Layer 排序；
- 预乘 Alpha；
- 2D 命中使用骨骼包围盒；
- 检查器可控制动画、速度、播放/暂停/时间。

### 7.3 视频/过场

- 视频布局：铺满、拉伸、完整显示；
- 过场：摄像机关键帧 + 视频 + 淡入淡出；
- 场景可设置开场自动播放。

---

## 8. 骨骼动画编辑器

> 完整图文手册：[SkeletalAnimationEditor.md](SkeletalAnimationEditor.md)

### 8.1 打开

菜单 **项目 → 骨骼动画编辑器**，或命令行：

```powershell
HXEditor.exe --skeletal-editor
```

### 8.2 简单页

- 选骨骼；
- 移动/旋转/拉伸；
- 记录关键帧；
- 时间轴播放/暂停/循环/改时长；
- 关键帧列表跳转/删除。

### 8.3 高级页

- 新增/删除骨骼；
- 改名、改父级（拒绝循环）；
- 重新计算法线；
- 绑定三角面到骨骼；
- 权重 0–1。

### 8.4 导入 FBX / MMD

工具栏“导入 FBX / MMD / glTF...”：

- `.fbx`
- `.pmx` / `.pmd`
- `.gltf` / `.glb` / `.dae` / `.obj`

依赖 `Tools/assimp/Assimp64.dll`。

### 8.5 保存

- `.hxskeledit` 是可继续编辑的骨骼文档；
- 运行时 `.hxskel` 是烘焙逐帧格式；工具栏“导出运行时 .hxskel...”会按当前动画 30 FPS 采样导出；
- 导出后可在资源面板作为骨骼模型加入场景。

---

## 9. 三角面建模

> 完整说明：[SkeletalAnimationEditor.md](SkeletalAnimationEditor.md) 第 5 节

入口：骨骼编辑器 → **三角面 / 建模**，或 `--skeletal-mesh`。

- 左侧三角面列表/过滤；
- 软件预览中左键选面；
- 修改 3 个共享顶点坐标；
- 拆分为 3 个三角面；
- 删除面、翻转法线；
- 绑定选中面到骨骼；
- 滚轮缩放、Yaw/Pitch/Distance 调视角。

这是三角面级直接建模，不是完整 DCC；不包含边环、倒角、布尔、UV 展开。

---

## 10. 物理 Jolt

- `PhysicsWorld` 使用 Jolt Physics；
- 动态/静态 Box；
- 胶囊体；
- Raycast；
- CharacterVirtual 角色控制器（运行时相机）；
- JobSystem 多线程物理；
- Object/BroadPhase 分层。

实体检查器：

- 物理开关；
- 使用重力；
- 碰撞箱；
- 胶囊体（FPS）；
- 碰撞尺寸。

### 10.1 角色

启用相机物理后，运行时使用 Jolt CharacterVirtual 处理地面与障碍。

### 10.2 射线

代码内：

```cpp
PhysicsWorld physics;
Vec3 hit;
float distance = 0.0f;
if (physics.Raycast(origin, direction, 100.0f, hit, distance)) { ... }
```

---

## 11. 过场 / 属性动画 / 视频

### 11.1 属性动画

项目 → 属性动画编辑器：

- 新建动画；
- 在选中对象上添加位置/旋转/缩放关键帧；
- 触发器：点击/进入/顺序；
- 等待播放完或直接打断；
- 顺序式是到时固定执行。

### 11.2 过场

项目 → 过场动画编辑器：

- 摄像机关键帧；
- 视频；
- 淡入淡出；
- 开场播放。

### 11.3 视频

场景可设置开场视频/过场；布局三种；视频不参与物理。

---

## 12. 打包 Windows 与 Android

### 12.1 测试打包

打包 → 测试打包（时间戳文件夹）  
输出 `Dist/运行时分发/HXEngine_运行时_测试_时间`。

### 12.2 发行打包

打包 → 发行打包（安装程序）  
生成运行时 MSI；需要 WiX Toolset 3.14。

### 12.3 资源包

打包 → 构建资源包（main*.obb）  
1GB 分段、7z 低压缩；Windows 运行时启动解压到 `Cache`。

### 12.4 Android

打包 → Android APK 打包；需要 Android SDK/NDK/Gradle。  
输出 APK；arm64 only。

### 12.5 输出目录

打包 → 输出目录设置；日志在 `<输出目录>/Logs`。

---

## 13. 日志与故障排查

### 13.1 日志位置

- 编辑器：`Build/Windows2019/bin/Release/HXEditor.log`
- 运行时：`HXEngine.log`
- 打包：`<输出目录>/Logs`

### 13.2 模块前缀

```text
[Renderer] ...
[Shadow] ...
[Assimp] ...
[Plugin] ...
[Skeleton] ...
[Jolt] ...
```

### 13.3 常见问题

| 现象 | 排查 |
|---|---|
| 打开项目失败 | 项目根目录是否有 `main.hxproj`；路径是否中文/权限 |
| 模型导入失败 | `Tools/assimp/Assimp64.dll`；格式是否支持；日志 `[Assimp]` |
| 骨骼编辑器导入后无骨骼 | 模型是否蒙皮；Assimp 是否含 PMX importer |
| 阴影不显示 | 方向光/强度/Shadow 资源；控制台警告 |
| 运行时黑屏 | 交换链/驱动；日志 Vulkan 设备；全屏/窗口尺寸 |
| 打包失败 | 依赖工具链；`Logs` 详细 transcript |
| Android 构建失败 | SDK/NDK/Gradle/JDK；`Build/AndroidBuild.log` |

### 13.4 崩溃

- 编辑器 `Crash.log` 含 DbgHelp 调用栈；
- 先看最后一条日志对应的模块；
- GPU 相关先更新驱动/切 Vulkan 版本。

---

## 14. 文件格式

| 扩展名 | 内容 |
|---|---|
| `.hxproj` | 项目配置 |
| `.hxscene` | 场景（当前 v20） |
| `.hxskel` | 运行时烘焙骨骼逐帧 |
| `.hxmesh` | 静态网格二进制缓存 |
| `.hxskeledit` | 骨骼编辑器可编辑文档 |
| `.hxmaterials` 等 | 材质/资源由场景或项目维护 |
| `.hxanim` | 属性动画/场景动画相关 |
| `.hxcutscene` | 过场 |

场景 v20 包括：实体变换、材质参数、点光源、材质池、父子、RectTransform、Capsule、地形外部 blob 引用等。

---

## 15. 架构与扩展

```text
HXCore      平台、窗口、日志、文件、项目、资源数据库、数学
HXRHI       Vulkan 上下文、交换链、Buffer、Texture、OffscreenTarget
HXRender    前向渲染、CSM、材质、Sprite、Spine、PostProcess、场景
HXRuntime   引擎上下文、运行时、物理(Jolt)、视频、视频、触控、插件
HXEditor    ImGui 编辑器、资源导入、骨骼编辑器、打包
```

### 15.1 骨骼编辑器扩展点

- `SkeletalEditor.h` 数据：Bone/Vertex/Keyframe/Animation；
- `LoadBinaryModel`：Assimp → 可编辑文档；
- `LoadEditDocument/SaveEditDocument`：文本格式；
- `DrawSimplePage/DrawAdvancedPage`：UI；
- `DrawMeshCanvas`：软件投影 + ImGui 绘制。

### 15.2 添加新面板

1. 在 `EditorApp.h` 加成员/`Draw` 方法；
2. 在 `EditorApp::Frame` 调用；
3. 菜单项打开；
4. 新面板尽量做成独立类，避免 `EditorApp.cpp` 继续膨胀。

---

## 16. 已知限制

1. 骨骼权重每顶点最多 2 根骨骼（LBS）。
2. 三角面编辑器不是完整 DCC：无边环、挤压、倒角、布尔、UV 展开。
3. MMD 的 IK/物理/表情不会自动转换。
4. Spine 使用内置 spine-cpp 4.2；MOC3 预览仍需 Cubism Core。
5. 插件 API 目前是 `Update/Shutdown` 级，没有场景编辑回调。
6. 模型导入是后台线程而非独立进程，崩溃隔离与主进程一致。
7. CSM 多线程录制尚未在 Validation Layer 下做长时间压力测试。
8. 材质资源目前是场景内参数池，不是独立 `.hxmaterial` 文件。
9. 角色控制器已接入运行时相机，但缺少完整的动画状态机/根运动。
10. 运行时 `.hxskel` 导出是 30 FPS 采样烘焙，不可逆。

---

*HXEngine 1.0.0 — 纯 Vulkan Windows/Android 引擎编辑器。*
