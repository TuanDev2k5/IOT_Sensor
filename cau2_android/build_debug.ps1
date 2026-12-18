param([switch]$DependenciesOnly)
$ErrorActionPreference = 'Stop'
$taskToolsRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..\.codex-tools\android'))
$taskToolchain = Get-Content -LiteralPath (Join-Path $taskToolsRoot 'toolchain.json') -Raw | ConvertFrom-Json
$env:JAVA_HOME = $taskToolchain.java_home
$env:ANDROID_HOME = $taskToolchain.sdk_root
$env:GRADLE_USER_HOME = Join-Path $taskToolsRoot 'gradle-cache'
$env:ANDROID_USER_HOME = Join-Path $taskToolsRoot 'android-user'
New-Item -ItemType Directory -Path $env:ANDROID_USER_HOME -Force | Out-Null
Set-Location -LiteralPath $PSScriptRoot
if ($DependenciesOnly) {
    & $taskToolchain.gradle --no-daemon :app:dependencies --configuration debugCompileClasspath
} else {
    & $taskToolchain.gradle --no-daemon :app:assembleDebug :app:lintDebug :app:testDebugUnitTest
}
exit $LASTEXITCODE
