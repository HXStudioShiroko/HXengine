# HXEngine 1.0.0 — 手动配置指南

本文按“用户手动安装工具链”的场景编写。所有路径与当前工程默认值一致；如果安装到其他位置，修改对应配置即可。

---

## 1. Visual Studio 2022

### 1.1 安装工作负载

打开 **Visual Studio Installer** → 修改 Visual Studio 2022 → 勾选：

- **使用 C++ 的桌面开发**（Desktop development with C++）
  - MSVC v143 - VS 2022 C++ x64/x86 生成工具
  - Windows 11 SDK（10.0.26100.0 或更新）
  - C++ CMake tools for Windows（可选，推荐）
- **.NET 桌面开发**（Editor 不需要，但安装器常默认勾选）

> 当前这台机器上的 `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools` 只有 MSBuild，没有 C++ 编译器（没有 `cl.exe` / `vcvars64.bat`）。因此本工程的 Win64 构建验证使用了已安装 C++ 工作负载的 **VS2019 v142**。VS2022 预设本身是正确的；安装上述工作负载后即可使用 `windows-vs2022` 预设。

### 1.2 验证

```powershell
& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products * `
  -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
```

有输出即表示 C++ 工具链已安装。也可以从开始菜单打开 **x64 Native Tools Command Prompt for VS 2022**，执行 `cl` 确认。

### 1.3 使用 VS2019 作为回退

工程保留 `windows-vs2019` 预设，`Tools\BuildWindows.ps1` 会在找不到 VS2022 C++ 工作负载时自动回退。VS2019 需要 16.11 或更新（本机 16.11.58）。

---

## 2. Vulkan SDK

### 2.1 安装

安装 **Vulkan SDK 1.4.357.0**（或更新），默认路径：

```
C:\VulkanSDK\1.4.357.0
```

安装后确认环境变量：

```powershell
$env:VULKAN_SDK
```

如果没有设置，CMake 会自动扫描 `C:/VulkanSDK/*` 并选择版本号最大的目录；也可以手动设置：

```powershell
[Environment]::SetEnvironmentVariable('VULKAN_SDK', 'C:\VulkanSDK\1.4.357.0', 'User')
```

### 2.2 验证

```powershell
& "$env:VULKAN_SDK\Bin\vulkaninfoSDK.exe" --summary
& "$env:VULKAN_SDK\Bin\glslc.exe" --version
```

`vulkaninfo` 应能看到你的 GPU 及其 `apiVersion`。本项目要求 GPU/驱动至少支持 Vulkan 1.0；Win64 选择 1.4 时如果驱动只支持 1.3，会自动降级并在日志中提示。

### 2.3 着色器编译

构建时 CMake 会调用：

```
%VULKAN_SDK%\Bin\glslc.exe --target-env=vulkan1.0 -fshader-stage=... -O ...
```

SPIR-V 被嵌入 C++ 头文件 `Build/.../generated/HXShaders.h`，因此发布时不需要复制 `.spv` 文件。修改 `Shaders/*.vert|frag` 后重新构建即可。

### 2.4 校验层（可选）

IDE 中勾选 Vulkan SDK 的 Validation Layers 组件。运行时加 `--validation`：

```powershell
.\HXRuntime.exe --validation --vulkan=1.2
```

Editor 也可通过 `--validation` 启动。未安装层时程序会打印警告并自动关闭校验。

---

## 3. Android 工具链

### 3.1 Android SDK 34

建议使用 Android Studio 的 SDK Manager 或命令行工具安装：

| 包 | 版本 |
|---|---|
| `platforms;android-34` | 34 |
| `build-tools;34.0.0` | 34.0.0 |
| `platform-tools` | 最新 |
| `cmake;3.22.1` | 3.22.1 |
| `ndk;27.2.12479018`（可选） | r27c |

本机 SDK 路径：`C:\android-sdk`。

`Platform\Android\local.properties`：

```properties
sdk.dir=C\:\\android-sdk
```

如果 SDK 在其他位置，修改这一行。

### 3.2 NDK r27c

本机 NDK 独立安装在：

```
E:\android-ndk-r27c
```

`Platform\Android\app\build.gradle` 中对应：

```groovy
ndkPath 'E:/android-ndk-r27c'
ndkVersion '27.2.12479018'
```

> `ndkPath` 与 `ndkVersion` 必须同时存在且匹配，否则 AGP 会报 `[CXX1100] android.ndkVersion is ... but android.ndkPath ... refers to a different version`。
>
> 如果 NDK 安装在 `C:\android-sdk\ndk\27.2.12479018`，可以删除 `ndkPath`，只保留 `ndkVersion`。

### 3.3 JDK 21

安装 Eclipse Temurin JDK 21：

```
C:\Program Files\Eclipse Adoptium\jdk-21.0.11.10-hotspot
```

设置：

```powershell
$env:JAVA_HOME = 'C:\Program Files\Eclipse Adoptium\jdk-21.0.11.10-hotspot'
```

AGP 8.5.x 要求 JDK 17+，Gradle 8.7 支持 JDK 21。

### 3.4 Gradle 8.7

本机：

```
C:\gradle-8.7\gradle-8.7\bin\gradle.bat
```

**重要坑：** 如果 `%USERPROFILE%\.gradle\gradle.properties` 中设置了 `org.gradle.java.home` 指向 JDK 8，项目级 `gradle.properties` 不会覆盖守护进程的 JDK 选择，AGP 会报：

```
No matching variant of com.android.tools.build:gradle:8.5.2
... compatible with Java 8 ...
```

解决方式（任选其一）：

1. 构建时显式指定（`Tools\BuildAndroid.ps1` 已内置）：

   ```powershell
   gradle --no-daemon "-Dorg.gradle.java.home=C:\Program Files\Eclipse Adoptium\jdk-21.0.11.10-hotspot" assembleDebug
   ```

2. 修改 `%USERPROFILE%\.gradle\gradle.properties`，把 `org.gradle.java.home` 改成 JDK 21（会影响所有 Gradle 项目）。

### 3.5 Maven 镜像

`Platform\Android\settings.gradle` 已配置：

```groovy
google()
maven { url 'https://maven.aliyun.com/repository/public' }
maven { url 'https://repo1.maven.org/maven2' }
```

原因：部分网络下 `repo.maven.apache.org` 的 TLS 握手会失败，Gradle 下载 AGP 依赖时报 `Remote host terminated the handshake`。Aliyun / repo1 作为镜像可以绕开。

### 3.6 构建 APK

```powershell
cd "E:\AB\HXEngine\Editor\1.0.0"
powershell -ExecutionPolicy Bypass -File Tools\BuildAndroid.ps1
```

等价手动命令：

```powershell
$env:JAVA_HOME = 'C:\Program Files\Eclipse Adoptium\jdk-21.0.11.10-hotspot'
$env:ANDROID_HOME = 'C:\android-sdk'
$env:ANDROID_SDK_ROOT = 'C:\android-sdk'
cd Platform\Android
& 'C:\gradle-8.7\gradle-8.7\bin\gradle.bat' --no-daemon `
  "-Dorg.gradle.java.home=$env:JAVA_HOME" assembleDebug
```

APK：

```
Platform\Android\app\build\outputs\apk\debug\app-debug.apk
```

默认包含 `arm64-v8a` 与 `x86_64` 两个 ABI；需要 32 位 ARM 时在 `app/build.gradle` 的 `abiFilters` 中加 `'armeabi-v7a'`。

### 3.7 安装到 MuMu

```powershell
$adb = 'E:\MUMU\MuMuPlayer\nx_main\adb.exe'
& $adb connect 127.0.0.1:5555
& $adb install -r Platform\Android\app\build\outputs\apk\debug\app-debug.apk
& $adb shell am start -n com.hxengine.runtime/android.app.NativeActivity
& $adb logcat -s HXEngine:V
```

MuMu 为 Android 15 / x86_64，驱动报告 Adreno 640、Vulkan 1.3，本项目以 1.2 初始化。

---

## 4. 构建与运行验证

### 4.1 Win64

```powershell
cmake --preset windows-vs2022
cmake --build --preset windows-vs2022-release
```

或：

```powershell
powershell -ExecutionPolicy Bypass -File Tools\BuildWindows.ps1 -Configuration Release
```

运行：

```powershell
cd Build\Windows\bin\Release
.\HXEditor.exe
.\HXRuntime.exe --vulkan=1.2
```

日志位于 exe 同目录的 `HXEngine.log` / `HXEditor.log`。

### 4.2 预期日志

```
Vulkan ready: NVIDIA GeForce MX450 | API 1.2.0 (requested 1.2.0) | validation OFF
Swapchain: 1600x900 | images 3 | format 50 | depth 126
ForwardRenderer ready: mesh + grid pipelines, 2 frames in flight
```

Android：

```
HXEngine Android runtime starting (Vulkan 1.2 default)
Android native window: 1600x900
Vulkan ready: Adreno (TM) 640 | API 1.2.0 (requested 1.2.0)
Swapchain: 1600x900 | images 4 | format 43 | depth 126
```

### 4.3 无交互截图

```powershell
.\HXRuntime.exe --vulkan=1.4 --frames=5 --screenshot=shot.bmp
.\HXEditor.exe --frames=6 --screenshot=editor.bmp
```

截图是 32 位 BMP，可用画图、ffmpeg 或 PowerShell 转 PNG：

```powershell
ffmpeg -i shot.bmp shot.png
```

### 4.4 生成 Windows MSI 安装程序

本机已安装 **WiX Toolset v3.14**：

```
C:\Program Files (x86)\WiX Toolset v3.14
```

构建：

```powershell
powershell -ExecutionPolicy Bypass -File Tools\BuildInstaller.ps1
```

输出：

```
Dist\HXEngine-编辑器-1.0.0-x64.msi
```

安装包特性：

- **per-user 安装**，不触发 UAC，不需要管理员权限
- 默认路径 `%LOCALAPPDATA%\HXEngine\Editor\1.0.0`
- 中文 WiX UI（`WixUI_InstallDir` + `WixUI_zh-CN.wxl`）
- 开始菜单和桌面快捷方式：HXEngine 编辑器 / HXEngine 运行时
- 安装编辑器、运行时、Config、README、Docs（含截图）
- 应用图标嵌入 `HXEditor.exe`，快捷方式和安装器共用
- ProductName、快捷方式、卸载项全部为中文

验证安装 → 启动 → 卸载：

```powershell
powershell -ExecutionPolicy Bypass -File Tools\BuildInstaller.ps1 -Test
```

单独安装/卸载：

```powershell
powershell -ExecutionPolicy Bypass -File Tools\BuildInstaller.ps1 -Install
powershell -ExecutionPolicy Bypass -File Tools\BuildInstaller.ps1 -Uninstall
```

> 注意：`Installer\HXEngineEditor.wxs` 的 ProductCode 固定为 1.0.0 版本；发布新版本时同时修改 `Version` 并生成新的 ProductCode，`UpgradeCode` 保持不变以支持 MajorUpgrade。

### 4.5 运行时打包（测试 / 发行）

编辑器菜单 **打包** 有两个选项，也可以直接运行脚本：

```powershell
# 测试：生成带时间戳的文件夹
powershell -ExecutionPolicy Bypass -File Tools\PackageRuntime.ps1 -Mode Test

# 发行：直接生成运行时 MSI
powershell -ExecutionPolicy Bypass -File Tools\PackageRuntime.ps1 -Mode Release
```

输出目录可以在编辑器 **打包 → 输出目录设置...** 中自定义；默认是工程根目录下的 `Dist`。每次打包会写入 `<输出目录>\Logs\打包_时间戳.log`，包含命令、工具输出、退出码和生成文件路径。

测试包输出：

```
Dist\运行时分发\HXEngine_运行时_测试_yyyyMMdd_HHmmss\
├─ HXRuntime.exe
├─ Config\HXEngine.ini
├─ Config\Scenes.hxscene
├─ 启动游戏.bat
├─ 打包说明.txt
├─ README.md
└─ Docs\
```

发行包输出：

```
Dist\HXEngine-运行时-1.0.0-x64.msi
```

- per-user 安装到 `%LOCALAPPDATA%\HXEngine\Runtime\1.0.0`
- 开始菜单/桌面快捷方式：**HXEngine 游戏**
- 卸载项：**HXEngine 运行时 1.0.0**
- 如果当前没有 `Config\Scenes.hxscene`，运行时使用“仅一个摄像机”的默认场景

编辑器内也可以通过命令行触发：

```powershell
.\HXEditor.exe --package-test --frames=4
.\HXEditor.exe --package-release --frames=4
```

### 4.6 项目、资源、动画与骨骼

- 项目文件：`<项目根目录>/main.hxproj`，打开目录时自动打开该文件
- 资源目录：`Assets/Images`、`Assets/Models`、`Assets/Videos`
- 资源清单：`Assets/assets.hxassets`
- 图片/视频导入需要 `Tools\ffmpeg\bin\ffmpeg.exe`；编辑器启动时也会尝试系统 ffmpeg
- FBX/glTF/GLB/DAE 骨骼导入需要 `Tools\assimp\Assimp64.dll`（工程内已内置）
- 模型导入可设置源单位（米/厘米/英寸/毫米）、整体缩放倍率和是否合并网格
- 静态 FBX/glTF 使用 Assimp `PreTransformVertices` 合并节点变换，避免节点/轴心导致的拉伸、错位、扭转
- 骨骼动画在导入时烘焙为 `.hxskel`，运行时和 Android 不再依赖 Assimp
- 属性动画/骨骼动画的触发在检查器“动画触发”中配置；支持等待播放完或直接打断
- 鼠标捕获：视图 → 鼠标捕获，ESC 释放；失焦/最小化自动释放
- 物理：场景级重力和自定义重力；对象可设置物理效果、使用重力、碰撞箱
- 资源包由 `Tools\BuildResourcePacks.ps1` 生成，默认每个 `mainN.obb` 不超过 1GB
- 单个资源文件超过 1GB 时单独打成超限 OBB，不截断；若超过 1GB，运行时 MSI 不嵌入资源包，会保留在 `资源包` 目录并提示手动复制
- 安装程序每次构建生成新的 ProductCode，并允许同版本覆盖安装；同时生成 ASCII 文件名副本 `HXEngine-Editor-1.0.0-x64.msi`
- 编辑器控制台常驻底部，显示时间戳、等级、过滤和完整构建输出；Android 构建另有 `Build\AndroidBuild.log` transcript
- 安装版没有源码时，`Tools\BuildAndroid.ps1` 自动使用 `Tools\AndroidTemplate.zip` 构建 APK
- `Tools\DependencyInstaller\HXEngine-Dependencies.html` 提供官方依赖直链；`HXEngine-Dependency-Installer.py` 负责检测、下载、执行安装器和解压
- 项目 **项目设置...** 统一配置 Android 包名、应用名、1920×1920 图标、触控、工具链和打包输出

---

## 5. 常见问题

| 现象 | 原因 / 解决 |
|---|---|
| `could not find any instance of Visual Studio` | VS2022 未安装 C++ 工作负载，或只装了 BuildTools；安装“使用 C++ 的桌面开发”，或使用 `-Vs2019` / `windows-vs2019` |
| `No matching variant ... compatible with Java 8` | Gradle 守护进程用了 JDK8（通常来自 `~/.gradle/gradle.properties`）；用 `-Dorg.gradle.java.home=<JDK21>` 覆盖 |
| `Remote host terminated the handshake` | Maven Central TLS 问题；使用 settings.gradle 中的 Aliyun / repo1 镜像 |
| `[CXX1100] android.ndkVersion ... different version` | `ndkPath` 与 `ndkVersion` 不匹配；改成一致，或删除 `ndkPath` |
| `CMake 3.22.1 ... 3.24 or higher is required` | Gradle 默认使用 SDK 内 CMake 3.22.1；本工程最低要求已降到 3.22 |
| Android 画面旋转 90° | 交换链已优先请求 `IDENTITY` 预变换；若设备不支持，需要按 `currentTransform` 旋转投影（当前未实现 270° 回退） |
| `VK_LAYER_KHRONOS_validation` 未找到 | 安装 Vulkan SDK 的 Validation Layers，或去掉 `--validation` |
| 找不到 `vulkan-1.lib` | 设置 `VULKAN_SDK`；CMake 会扫描 `C:/VulkanSDK/*` |
| 打开 Editor 中文显示为方块 | 需要 `C:/Windows/Fonts/msyh.ttc` 或 simhei/simsun；不存在的机器会回退默认字体 |

---

## 6. 目录与自定义点

| 想改什么 | 改哪里 |
|---|---|
| 默认 Vulkan 版本 | `HX_VULKAN_VERSION` CMake cache / `Config/HXEngine.ini` / Editor 菜单 |
| Android 默认版本 | `Platform/Android/app/build.gradle` 的 `-DHX_VULKAN_VERSION=1.2`（默认 1.2） |
| 窗口大小/标题 | `Config/HXEngine.ini`，或命令行 `--width/--height/--title` |
| 默认游戏场景 | `Source/HXRender/src/SceneManager.cpp` 的 `CreateGameDefault()`（仅一个摄像机） |
| 演示场景 | `SceneManager::CreateEditorDemo()`（三场景：展示厅 / 旋转展台 / 摄像机演示） |
| 2D HUD / 准星 | `Source/HXRuntime/src/EngineContext.cpp` 的 `DrawHud()`；`hud = false` 或 `--nohud` 关闭 |
| 着色器 | `Shaders/*.vert|frag` |
| Android 包名/ABI | `Platform/Android/app/build.gradle` |
| SDK/NDK/JDK 路径 | `Platform/Android/local.properties`、`app/build.gradle`、`Tools\BuildAndroid.ps1` |
