# Full pipeline: Blender assets -> C++ build -> Unreal map -> test screenshots.
# The Unreal editor window must be closed.
param([switch]$SkipBlender, [switch]$SkipMap, [switch]$SkipShots, [string[]]$Shots = @('start:0', 'back:180', 'town:0:10500/-2880/1200/-25'), [string]$Extra = '')
$ErrorActionPreference = 'Stop'
$Root = Resolve-Path (Join-Path $PSScriptRoot '..')
$Blender = 'C:\Users\TECHNOLAB 2\Tools\blender\blender.exe'
$BuildBat = 'C:\Users\TECHNOLAB 2\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat'

if (-not $SkipBlender) {
    & $Blender --background --factory-startup --python (Join-Path $PSScriptRoot 'Blender\build_assets.py') | Select-String 'HORHOR|Error|Traceback'
}
& $BuildBat HORHORGAMEEditor Win64 Development "-Project=$Root\HORHORGAME.uproject" -WaitMutex | Select-String 'error|Result:'
if ($LASTEXITCODE -ne 0) { throw 'C++ build failed' }
if (-not $SkipMap) { & (Join-Path $PSScriptRoot 'Unreal\run_build_map.ps1') }
if (-not $SkipShots) {
    & (Join-Path $PSScriptRoot 'Unreal\autoshot.ps1') -Shots $Shots -Extra $Extra
}
Write-Host 'REBUILD_ALL_DONE'
