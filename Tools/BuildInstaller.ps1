# ============================================================
#  HXEngine 1.0.0 - build the Windows Editor MSI installer
#  Requires WiX Toolset v3.14 (installed on this machine).
#  Usage:
#    powershell -ExecutionPolicy Bypass -File Tools\BuildInstaller.ps1
#    powershell -ExecutionPolicy Bypass -File Tools\BuildInstaller.ps1 -Test
# ============================================================
param(
    [switch]$Test,
    [switch]$Install,
    [switch]$Uninstall,
    [string]$OutputRoot = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$wixRoot = 'C:\Program Files (x86)\WiX Toolset v3.14'
$candle = Join-Path $wixRoot 'bin\candle.exe'
$light = Join-Path $wixRoot 'bin\light.exe'
if (-not (Test-Path $candle) -or -not (Test-Path $light)) {
    throw '未找到 WiX Toolset v3.14，请安装或修改 Tools\BuildInstaller.ps1 中的 wixRoot。'
}

$releaseCandidates = @(
    (Join-Path $root 'Build\Windows\bin\Release'),
    (Join-Path $root 'Build\Windows2019\bin\Release'),
    (Join-Path $root 'Build\Windows-Ninja\bin')
)
$exeDir = $releaseCandidates | Where-Object { Test-Path (Join-Path $_ 'HXEditor.exe') } | Select-Object -First 1
if (-not $exeDir) { throw '未找到 HXEditor.exe，请先构建 Win64 编辑器。' }

$objDir = Join-Path $root 'Build\Installer'
$distDir = if ($OutputRoot) { $OutputRoot } else { Join-Path $root 'Dist' }
$msi = Join-Path $distDir 'HXEngine-编辑器-1.0.0-x64.msi'
$icon = Join-Path $root 'Installer\Assets\HXEngine.ico'
New-Item -ItemType Directory -Force $objDir, $distDir | Out-Null
if (-not (Test-Path $icon)) {
    Push-Location $root
    try { py -3 (Join-Path $root 'Tools\MakeIcon.py') } finally { Pop-Location }
}

Write-Output "编辑器目录：$exeDir"
Write-Output "输出 MSI：$msi"

& $candle -arch x64 "-dExeDir=$exeDir" "-dSourceRoot=$root" -out "$objDir\" `
    (Join-Path $root 'Installer\HXEngineEditor.wxs')
if ($LASTEXITCODE -ne 0) { throw 'candle.exe 编译失败。' }

& $light -ext WixUIExtension `
    -loc (Join-Path $wixRoot 'SDK\wixui\WixUI_en-us.wxl') `
    -loc (Join-Path $wixRoot 'SDK\wixui\WixUI_zh-CN.wxl') `
    -cultures:zh-CN -out $msi (Join-Path $objDir 'HXEngineEditor.wixobj')
if ($LASTEXITCODE -ne 0) { throw 'light.exe 链接失败。' }

Get-Item $msi | Select-Object FullName, Length, LastWriteTime | Format-List

$installDir = Join-Path $env:LOCALAPPDATA 'HXEngine\Editor\1.0.0'
$msiexec = Join-Path $env:SystemRoot 'System32\msiexec.exe'

function Invoke-MsiExec([string]$arguments) {
    $process = Start-Process -FilePath $msiexec -ArgumentList $arguments -Wait -PassThru
    return $process.ExitCode
}

if ($Test) { $Install = $true }

if ($Install) {
    Write-Output '正在安装（当前用户，静默）...'
    $code = Invoke-MsiExec "/i `"$msi`" /qn /l*v `"$(Join-Path $objDir 'install.log')`""
    if ($code -ne 0) { throw "msiexec 安装失败：$code（请查看 Build\Installer\install.log）" }
    if (-not (Test-Path (Join-Path $installDir 'HXEditor.exe'))) { throw '安装后未找到 HXEditor.exe。' }
    Write-Output "已安装：$installDir"

    $startMenu = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\HXEngine'
    $desktop = [Environment]::GetFolderPath('Desktop')
    Write-Output "开始菜单：$startMenu"
    Get-ChildItem $startMenu -ErrorAction SilentlyContinue | Select-Object Name | Format-Table -AutoSize
    Get-ChildItem $desktop -Filter 'HXEngine 编辑器*.lnk' -ErrorAction SilentlyContinue |
        Select-Object Name | Format-Table -AutoSize

    $arp = Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\*' -ErrorAction SilentlyContinue |
        Where-Object { $_.DisplayName -like 'HXEngine*' }
    if ($arp) { Write-Output "卸载信息：$($arp.DisplayName) $($arp.DisplayVersion)" }

    if ($Test) {
        Write-Output '正在启动已安装的编辑器进行冒烟测试...'
        $shot = Join-Path $objDir 'installed_editor.bmp'
        Remove-Item $shot -ErrorAction SilentlyContinue
        $process = Start-Process -FilePath (Join-Path $installDir 'HXEditor.exe') `
            -ArgumentList @('--frames=4', "--screenshot=$shot") `
            -WorkingDirectory $installDir -PassThru -Wait
        Write-Output "已安装编辑器退出码=$($process.ExitCode) 截图=$(Test-Path $shot)"
    }
}

if ($Uninstall -or $Test) {
    Write-Output '正在卸载...'
    # Prefer the installed product code (works even if the MSI was rebuilt).
    $arp = Get-ChildItem 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall',
                           'HKLM:\Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall',
                           'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall' -ErrorAction SilentlyContinue |
        ForEach-Object { Get-ItemProperty $_.PSPath } |
        Where-Object { $_.DisplayName -like 'HXEngine*' } |
        Select-Object -First 1
    $uninstallTarget = if ($arp) { $arp.PSChildName } else { $msi }
    $code = Invoke-MsiExec "/x `"$uninstallTarget`" /qn /l*v `"$(Join-Path $objDir 'uninstall.log')`""
    if ($code -ne 0) { throw "msiexec 卸载失败：$code" }
    if (Test-Path (Join-Path $installDir 'HXEditor.exe')) { throw '卸载后仍残留 HXEditor.exe。' }
    Write-Output '已卸载。'
    # The editor creates editor_layout.ini at runtime; remove the test install root.
    Remove-Item (Join-Path $env:LOCALAPPDATA 'HXEngine') -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Output ''
Copy-Item $msi (Join-Path $distDir 'HXEngine-Editor-1.0.0-x64.msi') -Force
Write-Output "安装程序：$msi"
