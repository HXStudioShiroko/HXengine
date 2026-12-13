# ============================================================
#  HXEngine 1.0.0 - Win64 Vulkan version smoke test
#  Runs HXRuntime with Vulkan 1.0 .. 1.4, captures a BMP/PNG each time.
# ============================================================
param(
    [string]$Runtime = '',
    [int]$Frames = 5,
    [string]$OutputDir = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Runtime) {
    $candidates = @(
        (Join-Path $root 'Build\Windows\bin\Release\HXRuntime.exe'),
        (Join-Path $root 'Build\Windows2019\bin\Release\HXRuntime.exe'),
        (Join-Path $root 'Build\Windows-Ninja\bin\HXRuntime.exe')
    )
    $Runtime = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Runtime -or -not (Test-Path $Runtime)) { throw '未找到 HXRuntime.exe，请先构建运行时。' }
if (-not $OutputDir) { $OutputDir = Join-Path $root 'Build\Screenshots' }
New-Item -ItemType Directory -Force $OutputDir | Out-Null

$ffmpeg = 'E:\AB\ffmpeg-9.0.2-full_build\bin\ffmpeg.exe'
$results = @()
foreach ($version in @('1.0', '1.1', '1.2', '1.3', '1.4')) {
    $bmp = Join-Path $OutputDir "vulkan_$version.bmp"
    Remove-Item $bmp -ErrorAction SilentlyContinue
    & $Runtime "--demo" "--vulkan=$version" "--frames=$Frames" "--screenshot=$bmp" | Out-Null
    $code = $LASTEXITCODE
    $ok = (Test-Path $bmp)
    if ($ok -and (Test-Path $ffmpeg)) {
        & $ffmpeg -y -loglevel error -i $bmp ($bmp -replace '\.bmp$', '.png') | Out-Null
    }
    $results += [pscustomobject]@{ 'Vulkan 版本' = $version; '退出码' = $code; '截图' = $ok }
}
$results | Format-Table -AutoSize
if ($results.Where({ $_.'退出码' -ne 0 -or -not $_.'截图' }).Count -gt 0) {
    throw '有一个或多个 Vulkan 版本测试失败。'
}
Write-Output "全部版本通过。截图目录：$OutputDir"
