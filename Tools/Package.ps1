# ============================================================
#  HXEngine 1.0.0 - package Win64 binaries and the Android APK
#  Usage:
#    powershell -ExecutionPolicy Bypass -File Tools\Package.ps1
# ============================================================
param(
    [string]$Configuration = 'Release',
    [string]$ProjectRoot = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $root 'Dist'
$stage = Join-Path $dist 'HXEngine-1.0.0-Win64'
$zip = Join-Path $dist 'HXEngine-1.0.0-Win64.zip'
$apk = Join-Path $root 'Platform\Android\app\build\outputs\apk\debug\app-debug.apk'

$releaseCandidates = @(
    (Join-Path $root "Build\Windows\bin\$Configuration"),
    (Join-Path $root "Build\Windows2019\bin\$Configuration"),
    (Join-Path $root "Build\Windows-Ninja\bin")
)
$release = $releaseCandidates | Where-Object { Test-Path (Join-Path $_ 'HXEditor.exe') } | Select-Object -First 1
if (-not $release) { throw '未找到 HXEditor.exe，请先运行 Tools\BuildWindows.ps1。' }
if (-not (Test-Path $apk)) { throw '未找到 APK，请先运行 Tools\BuildAndroid.ps1。' }

New-Item -ItemType Directory -Force $dist | Out-Null
Remove-Item $stage -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item $zip -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $stage | Out-Null

Copy-Item (Join-Path $release 'HXEditor.exe') $stage
Copy-Item (Join-Path $release 'HXRuntime.exe') $stage
Copy-Item (Join-Path $release 'Config') (Join-Path $stage 'Config') -Recurse
Copy-Item (Join-Path $root 'README.md') $stage
Copy-Item (Join-Path $root 'Docs') (Join-Path $stage 'Docs') -Recurse
Copy-Item (Join-Path $root 'Tools') (Join-Path $stage 'Tools') -Recurse -Force
if (Test-Path (Join-Path $root 'Tools\7z.exe')) {
    Copy-Item (Join-Path $root 'Tools\7z.exe') $stage -Force
}
if ($ProjectRoot) {
    $packsDir = Join-Path $dist '资源包'
    & (Join-Path $PSScriptRoot 'BuildResourcePacks.ps1') -ProjectRoot $ProjectRoot -OutputRoot $packsDir -SegmentMB 1024
    if ($LASTEXITCODE -ne 0) { throw '资源包构建失败。' }
    Get-ChildItem $packsDir -Filter 'main*.obb' -File | Copy-Item -Destination $stage -Force
    Copy-Item (Join-Path $packsDir '7z.exe') $stage -Force -ErrorAction SilentlyContinue
}

Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip -CompressionLevel Optimal
Copy-Item $apk (Join-Path $dist 'HXEngine-1.0.0-Android-debug.apk') -Force
# Keep ASCII-named installer copies next to the portable package.
foreach ($pair in @(
    @((Join-Path $dist 'HXEngine-编辑器-1.0.0-x64.msi'), (Join-Path $dist 'HXEngine-Editor-1.0.0-x64.msi')),
    @((Join-Path $dist 'HXEngine-运行时-1.0.0-x64.msi'), (Join-Path $dist 'HXEngine-Runtime-1.0.0-x64.msi'))
)) {
    if (Test-Path $pair[0]) { Copy-Item $pair[0] $pair[1] -Force }
}

Write-Output ''
Write-Output '打包结果：'
Get-Item $zip, (Join-Path $dist 'HXEngine-1.0.0-Android-debug.apk') |
    Select-Object Name, Length, LastWriteTime | Format-Table -AutoSize
Write-Output 'Win64 说明：Vulkan 加载器由显卡驱动提供；MSVC 运行库已静态链接，无需安装 VC++ 运行库。'
