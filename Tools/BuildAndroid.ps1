# ============================================================
#  HXEngine 1.0.0 - Android APK build / install helper
#  Usage:
#    powershell -ExecutionPolicy Bypass -File Tools\BuildAndroid.ps1
#    powershell -ExecutionPolicy Bypass -File Tools\BuildAndroid.ps1 -Install -Run
#    powershell -ExecutionPolicy Bypass -File Tools\BuildAndroid.ps1 -ProjectRoot "D:\MyGame"
#
#  The installed editor has no engine source tree. It uses the self-contained
#  Tools\AndroidTemplate.zip (Gradle + XML + Java layer + prebuilt native libs),
#  extracts it under Build\AndroidProject and packages the project assets.
# ============================================================
param(
    [switch]$Install,
    [switch]$Run,
    [switch]$Release,
    [string]$Adb = 'adb',
    [string]$Jdk = '',
    [string]$AndroidSdk = '',
    [string]$AndroidNdk = '',
    [string]$GradlePath = '',
    [string]$ProjectRoot = '',
    [string]$LogPath = '',
    [string]$Ffmpeg = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $LogPath) {
    $LogPath = Join-Path $root 'Build\AndroidBuild.log'
}
$logDir = Split-Path -Parent $LogPath
if ($logDir) { New-Item -ItemType Directory -Force $logDir | Out-Null }
Start-Transcript -Path $LogPath -Force | Out-Null

try {
    Write-Output "==== HXEngine Android 构建 ===="
    Write-Output "编辑器根目录：$root"
    Write-Output "工程目录：$ProjectRoot"
    Write-Output "日志：$LogPath"

    $gradle = if ($GradlePath -and (Test-Path $GradlePath)) {
        $GradlePath
    } elseif (Get-Command gradle -ErrorAction SilentlyContinue) {
        (Get-Command gradle).Source
    } else {
        'gradle'
    }
    $jdk = if ($Jdk -and (Test-Path $Jdk)) { $Jdk } elseif ($env:JAVA_HOME -and (Test-Path $env:JAVA_HOME)) { $env:JAVA_HOME } else { '' }
    $sdk = if ($AndroidSdk -and (Test-Path $AndroidSdk)) { $AndroidSdk } elseif ($env:ANDROID_HOME -and (Test-Path $env:ANDROID_HOME)) { $env:ANDROID_HOME } elseif ($env:ANDROID_SDK_ROOT -and (Test-Path $env:ANDROID_SDK_ROOT)) { $env:ANDROID_SDK_ROOT } else { '' }
    $env:JAVA_HOME = $jdk
    $env:ANDROID_HOME = $sdk
    $env:ANDROID_SDK_ROOT = $sdk
    if ($AndroidNdk) { $env:ANDROID_NDK_ROOT = $AndroidNdk }

    if (-not $env:JAVA_HOME -or -not (Test-Path $env:JAVA_HOME)) { throw "未找到 JDK 21。请设置 JAVA_HOME 或用 -Jdk 指定路径。" }
    if (-not $env:ANDROID_NDK_ROOT -or -not (Test-Path $env:ANDROID_NDK_ROOT)) { throw "未找到 Android NDK。请设置 ANDROID_NDK_ROOT 或用 -AndroidNdk 指定路径。" }
    if (-not $env:ANDROID_HOME -or -not (Test-Path $env:ANDROID_HOME)) { throw "未找到 Android SDK。请设置 ANDROID_HOME 或用 -AndroidSdk 指定路径。" }
    if (-not (Test-Path $gradle) -and $gradle -ne 'gradle') { throw "未找到 Gradle：$gradle" }

    $hasSource = (Test-Path (Join-Path $root 'CMakeLists.txt')) -and
                 (Test-Path (Join-Path $root 'Source\HXRuntime\Android\AndroidMain.cpp'))
    if ($hasSource) {
        $androidDir = Join-Path $root 'Platform\Android'
        Write-Output "构建模式：完整源码（Gradle CMake/NDK）"
    } else {
        $templateZip = Join-Path $PSScriptRoot 'AndroidTemplate.zip'
        if (-not (Test-Path $templateZip)) {
            throw "安装目录没有 Android 模板：$templateZip；请重新安装编辑器或使用完整工程目录。"
        }
        $androidDir = Join-Path $root 'Build\AndroidProject'
        if (Test-Path $androidDir) { Remove-Item $androidDir -Recurse -Force }
        New-Item -ItemType Directory -Force $androidDir | Out-Null
        Expand-Archive -Path $templateZip -DestinationPath $androidDir -Force
        Write-Output "构建模式：自带 Android 模板（XML/Java/预编译 libhxruntime.so）"
        Write-Output "模板已解压：$androidDir"
    }

    if ($ProjectRoot) {
        if (-not (Test-Path (Join-Path $ProjectRoot 'main.hxproj'))) { throw "项目根目录缺少 main.hxproj：$ProjectRoot" }
        $assetsDir = Join-Path $androidDir 'app\src\main\assets'
        New-Item -ItemType Directory -Force $assetsDir | Out-Null
        Get-ChildItem $assetsDir -Force -ErrorAction SilentlyContinue | Remove-Item -Recurse -Force
        Copy-Item (Join-Path $ProjectRoot 'main.hxproj') $assetsDir -Force
        foreach ($dir in @('Assets', 'Config')) {
            $source = Join-Path $ProjectRoot $dir
            if (Test-Path $source) { Copy-Item $source (Join-Path $assetsDir $dir) -Recurse -Force }
        }
        Write-Output "Android 项目资源：$ProjectRoot"
    }

    # Android package / app name / icon from main.hxproj.
    $androidPackage = 'com.hxengine.runtime'
    $androidAppName = ''
    $androidIconRel = ''
    if ($ProjectRoot) {
        $projFile = Join-Path $ProjectRoot 'main.hxproj'
        if (Test-Path $projFile) {
            foreach ($line in Get-Content $projFile -Encoding UTF8) {
                $trim = $line.Trim()
                if ($trim.StartsWith('AndroidPackage=')) { $androidPackage = $trim.Substring(15).Trim() }
                elseif ($trim.StartsWith('AndroidAppName=')) { $androidAppName = $trim.Substring(15).Trim() }
                elseif ($trim.StartsWith('AndroidIcon=')) { $androidIconRel = $trim.Substring(12).Trim() }
            }
        }
    }
    if (-not $androidAppName) {
        $androidAppName = if ($ProjectRoot) { Split-Path $ProjectRoot -Leaf } else { 'HXEngine' }
    }
    if ($androidPackage -notmatch '^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$') {
        Write-Output "警告：包名不合规，使用 com.hxengine.runtime（原值：$androidPackage）"
        $androidPackage = 'com.hxengine.runtime'
    }
    Write-Output "Android 包名：$androidPackage"
    Write-Output "应用名称：$androidAppName"
    Write-Output "应用图标：$(if ($androidIconRel) { $androidIconRel } else { '模板默认图标' })"

    $gradleFile = Join-Path $androidDir 'app\build.gradle'
    if (Test-Path $gradleFile) {
        $gradleText = Get-Content $gradleFile -Raw -Encoding UTF8
        $gradleText = $gradleText -replace "applicationId '[^']*'", "applicationId '$androidPackage'"
        [System.IO.File]::WriteAllText($gradleFile, $gradleText, (New-Object System.Text.UTF8Encoding($false)))
    }

    # Screen orientation is patched from the project's Config/HXEngine.ini.
    $orientation = 'landscape'
    $orientationName = '横屏'
    if ($ProjectRoot) {
        $cfg = Join-Path $ProjectRoot 'Config\HXEngine.ini'
        if (Test-Path $cfg) {
            $match = Select-String -Path $cfg -Pattern '^\s*touchOrientation\s*=\s*(\d)' | Select-Object -First 1
            if ($match) {
                switch ([int]$match.Matches[0].Groups[1].Value) {
                    0 { $orientation = 'fullSensor'; $orientationName = '自动旋转' }
                    1 { $orientation = 'landscape'; $orientationName = '横屏' }
                    2 { $orientation = 'portrait'; $orientationName = '竖屏' }
                    3 { $orientation = 'reverseLandscape'; $orientationName = '反向横屏' }
                    4 { $orientation = 'reversePortrait'; $orientationName = '反向竖屏' }
                }
            }
        }
    }
    $manifest = Join-Path $androidDir 'app\src\main\AndroidManifest.xml'
    if (Test-Path $manifest) {
        $text = Get-Content $manifest -Raw -Encoding UTF8
        $label = $androidAppName.Replace('&', '&amp;').Replace('"', '&quot;')
        $text = $text -replace 'android:screenOrientation="[^"]*"', "android:screenOrientation=`"$orientation`""
        $text = $text -replace 'android:label="[^"]*"', "android:label=`"$label`""
        $text = $text -replace 'android:name="[^"]*NativeActivity"', 'android:name="com.hxengine.runtime.HXActivity"'
        $text = $text -replace 'android:name="\.HXActivity"', 'android:name="com.hxengine.runtime.HXActivity"'
        if ($text -notmatch 'android:icon=') {
            $text = $text -replace '<application', '<application android:icon="@mipmap/ic_launcher"'
        } else {
            $text = $text -replace 'android:icon="[^"]*"', 'android:icon="@mipmap/ic_launcher"'
        }
        [System.IO.File]::WriteAllText($manifest, $text, (New-Object System.Text.UTF8Encoding($false)))
        Write-Output "屏幕方向：$orientationName（$orientation）"
        Write-Output "Manifest：包名=$androidPackage 应用名=$androidAppName"
    } else {
        throw "AndroidManifest.xml 不存在：$manifest"
    }

    # 1920x1920 launcher icon, converted with ffmpeg.
    $resDir = Join-Path $androidDir 'app\src\main\res\mipmap-xxxhdpi'
    New-Item -ItemType Directory -Force $resDir | Out-Null
    $iconDst = Join-Path $resDir 'ic_launcher.png'
    if (-not $Ffmpeg) {
        $candidate = Join-Path $root 'Tools\ffmpeg\bin\ffmpeg.exe'
        if (Test-Path $candidate) { $Ffmpeg = $candidate }
    }
    $iconSrc = ''
    if ($androidIconRel) {
        $iconSrc = if ([System.IO.Path]::IsPathRooted($androidIconRel)) { $androidIconRel } else { Join-Path $ProjectRoot $androidIconRel }
    }
    if ($iconSrc -and (Test-Path $iconSrc) -and $Ffmpeg -and (Test-Path $Ffmpeg)) {
        $filter = 'scale=1920:1920:force_original_aspect_ratio=decrease,pad=1920:1920:(ow-iw)/2:(oh-ih)/2:color=0x00000000'
        & $Ffmpeg -y -loglevel error -i $iconSrc -vf $filter -frames:v 1 $iconDst
        if ($LASTEXITCODE -ne 0) { throw "应用图标转换失败：$iconSrc" }
        Write-Output "应用图标已转换：1920x1920 -> $iconDst"
    } else {
        Write-Output "应用图标：使用模板默认图标（未选择或 ffmpeg 不可用）"
    }

    $task = if ($Release) { 'assembleRelease' } else { 'assembleDebug' }
    Write-Output "Gradle：$gradle"
    Write-Output "JDK：$jdk"
    Write-Output "Android SDK：$sdk"
    Write-Output "NDK：$env:ANDROID_NDK_ROOT"
    Write-Output "Android 工程：$androidDir"
    Write-Output "任务：$task"
    Write-Output "---- Gradle 输出开始 ----"

    & $gradle --stop 2>&1 | Out-Null
    $env:GRADLE_OPTS = "-Dorg.gradle.java.home=$env:JAVA_HOME"
    & $gradle -p $androidDir --no-daemon "-Dorg.gradle.java.home=$env:JAVA_HOME" $task
    $gradleExit = $LASTEXITCODE
    Write-Output "---- Gradle 输出结束（退出码 $gradleExit）----"
    if ($gradleExit -ne 0) { throw "Android Gradle 构建失败，退出码 $gradleExit。" }

    $variant = if ($Release) { 'release' } else { 'debug' }
    $apk = Join-Path $androidDir "app\build\outputs\apk\$variant\app-$variant.apk"
    if (-not (Test-Path $apk)) { throw "未找到 APK：$apk" }
    $distDir = Join-Path $root 'Dist\Android'
    New-Item -ItemType Directory -Force $distDir | Out-Null
    $apkCopy = Join-Path $distDir "HXEngine-Android-$variant.apk"
    Copy-Item $apk $apkCopy -Force
    Write-Output "APK：$apk"
    Write-Output "APK 副本：$apkCopy"

    if ($Install) {
        if (-not (Test-Path $Adb)) { throw "未找到 adb：$Adb" }
        & $Adb connect 127.0.0.1:5555 2>&1 | Write-Output
        & $Adb install -r $apk 2>&1 | Write-Output
        if ($LASTEXITCODE -ne 0) { throw 'adb 安装失败。' }
        if ($Run) {
            & $Adb shell am force-stop $androidPackage 2>&1 | Write-Output
            & $Adb shell am start -n "$androidPackage/com.hxengine.runtime.HXActivity" 2>&1 | Write-Output
            Write-Output '已启动。查看日志：'
            Write-Output "  & '$Adb' logcat -s HXEngine:V"
        }
    }
    Write-Output "==== Android 构建成功 ===="
}
catch {
    Write-Output "==== Android 构建失败 ===="
    Write-Output "错误：$($_.Exception.Message)"
    Write-Output "位置：$($_.InvocationInfo.PositionMessage)"
    throw
}
finally {
    Stop-Transcript | Out-Null
}
