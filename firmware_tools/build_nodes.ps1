param(
    [string]$StudioProject = 'C:\Users\admin\SimplicityStudio\v5_workspace\do_an_ck',
    [string]$ArmBin = 'D:\SiliconLabs\developer\toolchains\gnu_arm\12.2.rel1_2023.7\bin',
    [string]$Make = 'D:\SiliconLabs\support\common\build\msys\1.0\bin\make.exe'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$source = Join-Path $repo 'firmware_efr32'
$build = Join-Path $StudioProject 'GNU ARM v12.2.1 - Default'
$images = Join-Path $repo 'firmware_images'
$stamp = Get-Date -Format 'yyyyMMdd_HHmmss_fff'
$backup = Join-Path $repo ('firmware_backups\before_cau2_' + $stamp)
foreach ($required in @($Make, (Join-Path $ArmBin 'arm-none-eabi-gcc.exe'), (Join-Path $build 'makefile'))) {
    if (-not (Test-Path -LiteralPath $required)) { throw "Missing: $required" }
}
$files = @(Get-ChildItem -LiteralPath $source -File -Recurse | Where-Object { $_.Extension -in '.c', '.h' })
New-Item -ItemType Directory -Path $backup -Force | Out-Null
# Back up the ACTUAL Studio sources and previous image before replacing any source.
foreach ($file in $files) {
    $relative = $file.FullName.Substring($source.Length + 1)
    $old = Join-Path $StudioProject $relative
    if (Test-Path -LiteralPath $old) {
        $backupFile = Join-Path $backup $relative
        New-Item -ItemType Directory -Path (Split-Path -Parent $backupFile) -Force | Out-Null
        Copy-Item -LiteralPath $old -Destination $backupFile
    }
}
foreach ($extension in @('s37','axf','hex','bin')) {
    $old = Join-Path $build ('do_an_ck.' + $extension)
    if (Test-Path -LiteralPath $old) { Copy-Item -LiteralPath $old -Destination $backup }
}
Write-Output "BACKUP: $backup"
foreach ($file in $files) {
    $relative = $file.FullName.Substring($source.Length + 1)
    $dest = Join-Path $StudioProject $relative
    New-Item -ItemType Directory -Path (Split-Path -Parent $dest) -Force | Out-Null
    Copy-Item -LiteralPath $file.FullName -Destination $dest -Force
    (Get-Item -LiteralPath $dest).LastWriteTime = Get-Date
}
New-Item -ItemType Directory -Path $images -Force | Out-Null
$utf8 = New-Object System.Text.UTF8Encoding($false)
$selection = Join-Path $source 'node_selection.h'
$studioSelection = Join-Path $StudioProject 'node_selection.h'
$originalSelection = [IO.File]::ReadAllText($selection)
$oldPath = $env:PATH
$manifest = @()
try {
    $env:PATH = $ArmBin + ';' + (Split-Path -Parent $Make) + ';' + $env:PATH
    # Finish with Cau 1 so Studio remains ready to build/demo the original application.
    foreach ($node in @(1, 2, 3, 0)) {
        $selected = $originalSelection -replace '(?m)^#define IOT_NODE_ID \d+\s*$', "#define IOT_NODE_ID $node"
        [IO.File]::WriteAllText($selection, $selected, $utf8)
        [IO.File]::WriteAllText($studioSelection, $selected, $utf8)
        (Get-Item -LiteralPath $studioSelection).LastWriteTime = Get-Date
        $folder = Join-Path $images ('node' + $node)
        New-Item -ItemType Directory -Path $folder -Force | Out-Null
        $log = Join-Path $folder 'build.log'
        Push-Location -LiteralPath $build
        try {
            & $Make -j4 all *> $log
            $buildResult = $LASTEXITCODE
        } finally { Pop-Location }
        if ($buildResult -ne 0) {
            Get-Content -LiteralPath $log -Tail 35
            throw "NODE $node build failed. See $log"
        }
        $warnings = @(Select-String -LiteralPath $log -Pattern 'warning:')
        if ($warnings.Count) { $warnings | ForEach-Object { Write-Output $_.Line } }
        foreach ($extension in @('s37','axf','hex','bin')) {
            Copy-Item -LiteralPath (Join-Path $build ('do_an_ck.' + $extension)) -Destination (Join-Path $folder ('node' + $node + '.' + $extension)) -Force
        }
        Copy-Item -LiteralPath $selection -Destination (Join-Path $folder 'node_selection.h') -Force
        $imageFile = Join-Path $folder ('node' + $node + '.s37')
        $manifest += [pscustomobject]@{node_id=$node; image=$imageFile; sha256=(Get-FileHash -LiteralPath $imageFile).Hash; warnings=$warnings.Count}
        Write-Output "NODE $node BUILD_OK warnings=$($warnings.Count) image=$imageFile"
    }
    $manifest | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $images 'manifest.json') -Encoding UTF8
} finally {
    [IO.File]::WriteAllText($selection, $originalSelection, $utf8)
    [IO.File]::WriteAllText($studioSelection, $originalSelection, $utf8)
    (Get-Item -LiteralPath $studioSelection).LastWriteTime = Get-Date
    $env:PATH = $oldPath
}
foreach ($file in $files) {
    $relative = $file.FullName.Substring($source.Length + 1)
    if ((Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath (Join-Path $StudioProject $relative)).Hash) {
        throw "Source sync mismatch: $relative"
    }
}
Write-Output 'ALL_VARIANTS_BUILT_AND_FIRMWARE_COPIES_MATCH'
