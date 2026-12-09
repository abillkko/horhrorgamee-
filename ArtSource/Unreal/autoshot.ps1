# Test screenshots: runs the game (-game) several times, each saves Saved/AutoShots/<name>.png and <name>.log
# Shot format: name:yaw  or  name:yaw:x/y/z/absYaw  (teleport, centimetres)
# -Extra adds game arguments to every shot, e.g. -Extra '-SkinwalkerTest -AutoShotTime=8'
param([string[]]$Shots = @('start:0', 'back:180', 'town:0:10500/-2880/1200/-25'), [string]$Extra = '')
$Engine = 'C:\Users\TECHNOLAB 2\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
$Root = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$Project = Join-Path $Root 'HORHORGAME.uproject'
$OutDir = Join-Path $Root 'Saved\AutoShots'
New-Item -ItemType Directory -Force $OutDir | Out-Null
foreach ($s in $Shots) {
    $parts = $s.Split(':')
    $name, $yaw = $parts[0], $parts[1]
    $argList = @("`"$Project`"", '-game', '-windowed', '-ResX=1280', '-ResY=720', '-AutoShot', "-AutoShotName=$name", '-nosplash',
        "-abslog=`"$(Join-Path $OutDir ($name + '.log'))`"")
    if ($parts.Count -ge 3) { $argList += "-AutoShotAt=$($parts[2].Replace('/', ','))" } elseif ($yaw) { $argList += "-AutoShotYaw=$yaw" }
    if ($Extra) { $argList += $Extra.Split(' ') }
    $p = Start-Process $Engine -ArgumentList $argList -PassThru
    if (-not $p.WaitForExit(300000)) { $p.Kill(); Write-Host "TIMEOUT $name" } else { Write-Host "SHOT $name exit $($p.ExitCode)" }
}
Write-Host 'AUTOSHOT_DONE'
