# ============================================================
#  HXEngine 资源包（main1.obb, main2.obb ...）
#  每个包不超过 1GB，使用 7z 低压缩（-mx=1），优先降低解压时间。
# ============================================================
param(
    [Parameter(Mandatory = $true)][string]$ProjectRoot,
    [string]$OutputRoot = '',
    [string]$SevenZip = 'C:\Program Files\7-Zip\7z.exe',
    [int]$SegmentMB = 1024
)

$ErrorActionPreference = 'Stop'
$ProjectRoot = (Resolve-Path $ProjectRoot).Path
if (-not $OutputRoot) { $OutputRoot = Join-Path $ProjectRoot 'Dist\资源包' }
if (-not (Test-Path $SevenZip)) { throw "未找到 7z.exe：$SevenZip" }
if (-not (Test-Path (Join-Path $ProjectRoot 'main.hxproj'))) { throw "项目根目录缺少 main.hxproj" }
if ($SegmentMB -lt 16) { $SegmentMB = 16 }
$segmentBytes = [int64]$SegmentMB * 1MB

New-Item -ItemType Directory -Force $OutputRoot | Out-Null
Get-ChildItem $OutputRoot -Filter 'main*.obb' -File -ErrorAction SilentlyContinue | Remove-Item -Force

$files = @()
$files += Get-Item (Join-Path $ProjectRoot 'main.hxproj')
foreach ($dir in @('Assets', 'Config')) {
    $path = Join-Path $ProjectRoot $dir
    if (Test-Path $path) {
        $files += Get-ChildItem $path -Recurse -File | Where-Object {
            $_.FullName -notmatch '\\Cache\\' -and $_.FullName -notmatch '\\Dist\\'
        }
    }
}
if ($files.Count -eq 0) { throw '项目没有可打包文件' }

$groups = @()
$current = @()
$currentSize = [int64]0
foreach ($file in ($files | Sort-Object FullName)) {
    if ($file.Length -gt $segmentBytes) {
        if ($current.Count -gt 0) {
            $groups += ,$current
            $current = @()
            $currentSize = [int64]0
        }
        # Never split/truncate a single asset. It gets its own oversized OBB.
        Write-Output ("警告：单个文件 {0} 为 {1:N1} MB，超过 {2} MB 分段上限；将单独打包为超限 OBB，不截断文件。" -f `
            $file.Name, ($file.Length / 1MB), $SegmentMB)
        $groups += ,@($file)
        continue
    }
    if ($current.Count -gt 0 -and ($currentSize + $file.Length) -gt $segmentBytes) {
        $groups += ,$current
        $current = @()
        $currentSize = [int64]0
    }
    $current += $file
    $currentSize += $file.Length
}
if ($current.Count -gt 0) { $groups += ,$current }

$sevenZipDir = Split-Path -Parent $SevenZip
Push-Location $ProjectRoot
try {
    for ($i = 0; $i -lt $groups.Count; $i++) {
        $index = $i + 1
        $listFile = Join-Path $env:TEMP "hxpacks_$PID_$index.txt"
        $archive = Join-Path $OutputRoot "main$index.obb"
        $groups[$i] | ForEach-Object {
            $relative = $_.FullName.Substring($ProjectRoot.Length).TrimStart('\', '/')
            Add-Content -Path $listFile -Value $relative -Encoding UTF8
        }
        & $SevenZip a -t7z -mx=1 -y $archive "@$listFile"
        if ($LASTEXITCODE -ne 0) { throw "7z 打包失败：main$index.obb" }
        Remove-Item $listFile -Force -ErrorAction SilentlyContinue
        $info = Get-Item $archive
        Write-Output ("资源包 {0}: {1:N1} MB（未分卷、未截断）" -f $info.Name, ($info.Length / 1MB))
    }
    # A launcher needs 7z.exe next to the executable for mounting.
    Copy-Item $SevenZip (Join-Path $OutputRoot '7z.exe') -Force
    Write-Output "资源包已生成：$OutputRoot"
}
finally {
    Pop-Location
}
