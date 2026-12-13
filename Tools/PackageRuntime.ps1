# ============================================================
#  HXEngine 1.0.0 - Runtime 打包（测试 / 发行）
#  测试：生成带时间戳的运行时文件夹
#  发行：直接生成运行时 MSI 安装程序
# ============================================================
param(
    [ValidateSet('Test', 'Release')]
    [string]$Mode = 'Test',
    [string]$ExeDir = '',
    [string]$SceneFile = '',
    [string]$OutputRoot = '',
    [string]$ProjectRoot = '',
    [string]$SevenZip = 'C:\Program Files\7-Zip\7z.exe',
    [int]$MaxEmbeddedPackMB = 1024
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

if (-not $ExeDir) {
    $candidates = @(
        (Join-Path $root 'Build\Windows\bin\Release'),
        (Join-Path $root 'Build\Windows2019\bin\Release'),
        (Join-Path $root 'Build\Windows-Ninja\bin')
    )
    $ExeDir = $candidates | Where-Object { Test-Path (Join-Path $_ 'HXRuntime.exe') } | Select-Object -First 1
}
if (-not $ExeDir -or -not (Test-Path (Join-Path $ExeDir 'HXRuntime.exe'))) {
    throw '未找到 HXRuntime.exe，请先构建 Win64 运行时。'
}
if (-not $OutputRoot) { $OutputRoot = Join-Path $root 'Dist' }
if ($ProjectRoot -and -not $SceneFile) { $SceneFile = Join-Path $ProjectRoot 'Config\Scenes.hxscene' }
if (-not $SceneFile) { $SceneFile = Join-Path $ExeDir 'Config\Scenes.hxscene' }

$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$testRoot = Join-Path $OutputRoot '运行时分发'
$packsDir = Join-Path $OutputRoot '资源包'
$packs = @()
if ($ProjectRoot) {
    if (-not (Test-Path (Join-Path $ProjectRoot 'main.hxproj'))) { throw '项目根目录缺少 main.hxproj' }
    & (Join-Path $PSScriptRoot 'BuildResourcePacks.ps1') -ProjectRoot $ProjectRoot -OutputRoot $packsDir -SevenZip $SevenZip -SegmentMB 1024
    if ($LASTEXITCODE -ne 0) { throw '资源包构建失败。' }
    $packs = @(Get-ChildItem $packsDir -Filter 'main*.obb' -File)
}

if ($Mode -eq 'Test') {
    $folder = Join-Path $testRoot "HXEngine_运行时_测试_$stamp"
    New-Item -ItemType Directory -Force $folder | Out-Null

    Copy-Item (Join-Path $ExeDir 'HXRuntime.exe') $folder -Force
    $configDir = Join-Path $folder 'Config'
    New-Item -ItemType Directory -Force $configDir | Out-Null
    Copy-Item (Join-Path $ExeDir 'Config\HXEngine.ini') $configDir -Force
    if (Test-Path $SceneFile) {
        Copy-Item $SceneFile (Join-Path $configDir 'Scenes.hxscene') -Force
    }
    foreach ($pack in $packs) { Copy-Item $pack.FullName $folder -Force }
    if ($packs.Count -gt 0) {
        if (Test-Path $SevenZip) { Copy-Item $SevenZip (Join-Path $folder '7z.exe') -Force }
        if (Test-Path (Join-Path $root 'Tools\7z.exe')) { Copy-Item (Join-Path $root 'Tools\7z.exe') (Join-Path $folder '7z.exe') -Force }
    }
    if (Test-Path (Join-Path $root 'README.md')) {
        Copy-Item (Join-Path $root 'README.md') $folder -Force
    }
    if (Test-Path (Join-Path $root 'Docs')) {
        Copy-Item (Join-Path $root 'Docs') (Join-Path $folder 'Docs') -Recurse -Force
    }

    $launcher = "@echo off`r`ncd /d `"%~dp0`"`r`nstart `"`" HXRuntime.exe`r`n"
    Set-Content -Path (Join-Path $folder '启动游戏.bat') -Value $launcher -Encoding ASCII

    $notes = @"
HXEngine 运行时测试包
生成时间：$stamp
启动方式：双击“启动游戏.bat”，或直接运行 HXRuntime.exe。
资源包：main*.obb（首次启动由 7z.exe 解压到 Cache）。
发行打包会生成 MSI 安装程序。
"@
    Set-Content -Path (Join-Path $folder '打包说明.txt') -Value $notes -Encoding UTF8

    Write-Output "测试包已生成：$folder"
    exit 0
}

# ---- 发行：生成运行时 MSI ----
$wixRoot = 'C:\Program Files (x86)\WiX Toolset v3.14'
$candle = Join-Path $wixRoot 'bin\candle.exe'
$light = Join-Path $wixRoot 'bin\light.exe'
if (-not (Test-Path $candle) -or -not (Test-Path $light)) {
    throw '未找到 WiX Toolset 3.14，请先安装 WiX。'
}

$objDir = Join-Path $ExeDir '..\..\..\..\Build\RuntimeInstaller'
New-Item -ItemType Directory -Force $objDir | Out-Null
New-Item -ItemType Directory -Force $OutputRoot | Out-Null
$msi = Join-Path $OutputRoot 'HXEngine-运行时-1.0.0-x64.msi'
$hasScene = if (Test-Path $SceneFile) { '1' } else { '0' }
$oversizePack = $packs | Where-Object { $_.Length -gt ([int64]$MaxEmbeddedPackMB * 1MB) } | Select-Object -First 1
$hasPacks = if ($packs.Count -gt 0 -and -not $oversizePack) { '1' } else { '0' }
if ($oversizePack -and $hasPacks -eq '0') {
    Write-Output ("警告：资源包 {0} 为 {1:N1} MB，单文件已超过 {2} MB 嵌入上限；MSI 不嵌入该包，避免安装失败。资源包保留在 {3}，不会截断。" -f `
        $oversizePack.Name, ($oversizePack.Length / 1MB), $MaxEmbeddedPackMB, $packsDir)
    $notesPath = Join-Path $OutputRoot '资源包过大_请手动复制.txt'
    $notes = @"
本安装程序的资源包中有单个文件超过 1GB，为避免 MSI 安装失败，未把 main*.obb 嵌入安装包。
资源包完整保留在：
$packsDir
安装完成后，请把此目录中的 main*.obb 和 7z.exe 复制到 HXRuntime.exe 同目录即可运行。
文件没有被截断或分卷。
"@
    Set-Content -Path $notesPath -Value $notes -Encoding UTF8
}

Write-Output "运行时目录：$ExeDir"
Write-Output "场景文件：$SceneFile（存在=$hasScene）"
Write-Output "资源包：$($packs.Count) 个（嵌入 MSI=$hasPacks）"
Write-Output "输出 MSI：$msi"

$packWxs = Join-Path $objDir 'ResourcePacks.wxs'
$wxsFiles = @((Join-Path $root 'Installer\HXEngineRuntime.wxs'))
if ($hasPacks -eq '1') {
    $heat = Join-Path $wixRoot 'bin\heat.exe'
    & $heat dir $packsDir -cg ResourcePacks -gg -g1 -sfrag -srd -sreg -dr INSTALLDIR -var var.PackSource -out $packWxs
    if ($LASTEXITCODE -ne 0) { throw 'heat.exe 收集资源包失败。' }
    # Per-user MSI components need HKCU KeyPath; heat defaults to the File.
    $packText = Get-Content $packWxs -Raw -Encoding UTF8
    $packText = $packText -replace '<File ([^>]*?)KeyPath="yes"([^>]*?)/>', '<File $1$2/>'
    $packText = [regex]::Replace($packText, '<Component Id="([^"]+)"([^>]*)>', {
        param($match)
        $id = $match.Groups[1].Value
        '<Component Id="' + $id + '"' + $match.Groups[2].Value + '>' +
        '<RegistryKey Root="HKCU" Key="Software\HXEngine\Runtime\Packs">' +
        '<RegistryValue Name="' + $id + '" Type="integer" Value="1" KeyPath="yes" />' +
        '</RegistryKey>'
    })
    Set-Content -Path $packWxs -Value $packText -Encoding UTF8
    $wxsFiles += $packWxs
    & $candle -arch x64 "-dExeDir=$ExeDir" "-dSourceRoot=$root" "-dHasScene=$hasScene" "-dHasPacks=1" `
        "-dPackSource=$packsDir" "-dSceneFile=$SceneFile" -out "$objDir\" @wxsFiles
} else {
    & $candle -arch x64 "-dExeDir=$ExeDir" "-dSourceRoot=$root" "-dHasScene=$hasScene" "-dHasPacks=0" `
        "-dSceneFile=$SceneFile" -out "$objDir\" @wxsFiles
}
if ($LASTEXITCODE -ne 0) { throw 'candle.exe 失败。' }

$objects = @((Join-Path $objDir 'HXEngineRuntime.wixobj'))
if ($hasPacks -eq '1') { $objects += (Join-Path $objDir 'ResourcePacks.wixobj') }

& $light -ext WixUIExtension `
    -loc (Join-Path $wixRoot 'SDK\wixui\WixUI_en-us.wxl') `
    -loc (Join-Path $wixRoot 'SDK\wixui\WixUI_zh-CN.wxl') `
    -cultures:zh-CN -out $msi @objects
if ($LASTEXITCODE -ne 0) { throw 'light.exe 失败。' }

Remove-Item (Join-Path $OutputRoot '*.wixpdb') -Force -ErrorAction SilentlyContinue
Copy-Item $msi (Join-Path $OutputRoot 'HXEngine-Runtime-1.0.0-x64.msi') -Force
Write-Output "发行安装程序已生成：$msi"
