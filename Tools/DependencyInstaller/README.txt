HXEngine 依赖安装向导
=====================

双击 Start-Dependency-Installer.bat：
- 用默认浏览器打开 HXEngine-Dependencies.html
- 同时启动 Python 安装助手

网页版：
- 勾选缺失组件
- “下载勾选”打开官方直链
- “复制勾选直链”生成下载清单
- 浏览器不能直接执行安装程序或解压到指定目录，这是浏览器安全限制

Python 助手：
- 自动检测已安装组件
- 下载 exe / msi / zip
- exe / msi 直接启动安装向导
- zip 解压到“安装/解压根目录”
- Android 命令行工具安装后自动执行 sdkmanager 安装 Android 34

官方直链：
- Visual Studio 2022: https://aka.ms/vs/17/release/vs_community.exe
- Visual Studio 2019: https://aka.ms/vs/16/release/vs_community.exe
- Gradle 8.7: https://services.gradle.org/distributions/gradle-8.7-bin.zip
- JDK 21: https://api.adoptium.net/v3/binary/latest/21/ga/windows/x64/jdk/hotspot/normal/eclipse?project=jdk
- Android cmdline-tools: https://dl.google.com/android/repository/commandlinetools-win-11076708_latest.zip
- Android NDK r27c: https://dl.google.com/android/repository/android-ndk-r27c-windows.zip
- WiX 3.14.1: https://github.com/wixtoolset/wix3/releases/download/wix3141rtm/wix314-binaries.zip
- 7-Zip 26.02: https://github.com/ip7z/7zip/releases/download/26.02/7z2602-x64.exe

Android SDK 34 组件：
  sdkmanager --sdk_root=C:\android-sdk "platforms;android-34" "build-tools;34.0.0" "platform-tools"

Python 3.9+ 需要支持 tkinter（Windows 官方 Python 安装包默认包含）。
