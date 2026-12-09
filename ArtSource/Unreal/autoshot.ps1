# Test screenshots: runs the game (-game) several times, each saves Saved/AutoShots/<name>.png
# Shot format: name:yaw  or  name:yaw:x/y/z/absYaw  (teleport, centimetres)
param([string[]]$Shots = @('start:0', 'back:180', 'town:0:10500/-2880/1200/-25'))
$Engine = 'C:\Users\TECHNOLAB 2\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
$Project = Resolve-Path (Join-Path $PSScriptRoot '..\..\HORHORGAME.uproject')
foreach ($s in $Shots) {
    $parts = $s.Split(':')
    $name, $yaw = $parts[0], $parts[1]
    $argList = @("`"$Project`"", '-game', '-windowed', '-ResX=1280', '-ResY=720', '-AutoShot', "-AutoShotName=$name", '-nosplash')
    if ($parts.Count -ge 3) { $argList += "-AutoShotAt=$($parts[2].Replace('/', ','))" } else { $argList += "-AutoShotYaw=$yaw" }
    $p = Start-Process $Engine -ArgumentList $argList -PassThru
    if (-not $p.WaitForExit(240000)) { $p.Kill(); Write-Host "TIMEOUT $name" } else { Write-Host "SHOT $name exit $($p.ExitCode)" }
}
Write-Host 'AUTOSHOT_DONE'
