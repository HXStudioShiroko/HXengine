# ============================================================
#  HXEngine 1.0.0 - Windows build helper
#  Usage:
#    powershell -ExecutionPolicy Bypass -File Tools\BuildWindows.ps1
#    powershell -ExecutionPolicy Bypass -File Tools\BuildWindows.ps1 -Configuration Debug
#    powershell -ExecutionPolicy Bypass -File Tools\BuildWindows.ps1 -Vs2019
# ============================================================
param(
    [ValidateSet('Debug', 'Release', 'RelWithDebInfo')]
    [string]$Configuration = 'Release',
    [string]$VulkanVersion = '1.2',
    [switch]$Vs2019,
    [switch]$RuntimeOnly,
    [string]$CMakePath = '',
    [string]$VulkanSdk = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

# Installed editors ship a prebuilt runtime but no Source/CMakeLists.txt.
# Keep "Build Windows" usable there instead of failing on a missing CMake project.
if (-not (Test-Path (Join-Path $root 'CMakeLists.txt')) -and (Test-Path (Join-Path $root 'HXRuntime.exe'))) {
    $output = Join-Path $root 'Build\Windows2019\bin\Release'
    New-Item -ItemType Directory -Force $output | Out-Null
    Copy-Item (Join-Path $root 'HXRuntime.exe') $output -Force
    if (-not $RuntimeOnly -and (Test-Path (Join-Path $root 'HXEditor.exe'))) {
        Copy-Item (Join-Path $root 'HXEditor.exe') $output -Force
    }
    if (Test-Path (Join-Path $root 'Config')) {
        Copy-Item (Join-Path $root 'Config') $output -Recurse -Force
    }
    Write-Output '安装版没有源码工程，使用随安装包提供的预编译运行时。'
    Write-Output "构建完成：$output"
    Write-Output "  运行时：$output\HXRuntime.exe"
    exit 0
}
$cmake = if ($CMakePath -and (Test-Path $CMakePath)) {
    $CMakePath
} elseif (Get-Command cmake -ErrorAction SilentlyContinue) {
    (Get-Command cmake).Source
} else {
    'cmake'
}
if ($VulkanSdk) { $env:VULKAN_SDK = $VulkanSdk }

function Test-VcTools([string]$versionRange) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { return $false }
    $result = & $vswhere -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
        -version $versionRange -property installationPath 2>$null
    return [bool]$result
}

$generator = 'Visual Studio 17 2022'
$buildDir = Join-Path $root 'Build\Windows'
$useVs2019 = [bool]$Vs2019

if (-not $useVs2019 -and -not (Test-VcTools '[17,18)')) {
    Write-Warning '未找到带 C++ 工作负载的 Visual Studio 2022，回退到 Visual Studio 2019。'
    $useVs2019 = $true
}
if ($useVs2019) {
    $generator = 'Visual Studio 16 2019'
    $buildDir = Join-Path $root 'Build\Windows2019'
}

Write-Output "CMake：$cmake"
Write-Output "生成器：$generator"
Write-Output "构建目录：$buildDir"
Write-Output "Vulkan：$VulkanVersion"

& $cmake -S $root -B $buildDir -G $generator -A x64 "-DHX_VULKAN_VERSION=$VulkanVersion"
if ($LASTEXITCODE -ne 0) { throw 'CMake 配置失败。' }

$targets = if ($RuntimeOnly) { @('HXRuntime') } else { @('HXEditor', 'HXRuntime') }
& $cmake --build $buildDir --config $Configuration --target $targets -- /m
if ($LASTEXITCODE -ne 0) { throw '构建失败。' }

$output = Join-Path $buildDir "bin\$Configuration"
Write-Output ''
Write-Output "构建完成：$output"
if (-not $RuntimeOnly) { Write-Output "  编辑器：$output\HXEditor.exe" }
Write-Output "  运行时：$output\HXRuntime.exe"
