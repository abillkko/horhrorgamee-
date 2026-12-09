# Two game instances on this PC: listen server + client on 127.0.0.1.
# Skinwalker spawns disguised (blue parka). Client sends 2 fake voice phrases (-FakeVoice),
# the skinwalker must replay them on both machines. Screenshots: Saved/AutoShots/mp_server.png, mp_client.png
$Engine = 'C:\Users\TECHNOLAB 2\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
$Root = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$Project = Join-Path $Root 'HORHORGAME.uproject'
$Out = Join-Path $Root 'Saved\AutoShots'
New-Item -ItemType Directory -Force $Out | Out-Null
$common = @('-game', '-windowed', '-ResX=960', '-ResY=540', '-nosplash', '-AutoShot', '-AutoShotFaceSkinwalker')
$server = Start-Process $Engine -PassThru -ArgumentList (@("`"$Project`"", '/Game/Maps/L_Mountain?listen') + $common +
    @('-AutoShotName=mp_server', '-AutoShotTime=24', '-SkinwalkerTest=disguise', "-abslog=`"$Out\mp_server.log`""))
Start-Sleep -Seconds 8
$client = Start-Process $Engine -PassThru -ArgumentList (@("`"$Project`"", '127.0.0.1') + $common +
    @('-AutoShotName=mp_client', '-AutoShotTime=20', '-FakeVoice', "-abslog=`"$Out\mp_client.log`""))
$null = $client.WaitForExit(240000)
$null = $server.WaitForExit(240000)
Write-Host "SERVER exit $($server.ExitCode) CLIENT exit $($client.ExitCode)"
Select-String -Path "$Out\mp_client.log" -Pattern 'Welcomed by server|Browse:|NetworkFailure|TravelFailure' | ForEach-Object { $_.Line.Substring(0, [Math]::Min(200, $_.Line.Length)) }
foreach ($n in 'mp_server', 'mp_client') {
    Write-Host "--- $n voice"
    Select-String -Path "$Out\$n.log" -Pattern 'Voice clip|Mimic|mimics|phrase recording|No microphone' | ForEach-Object { $_.Line.Substring(0, [Math]::Min(200, $_.Line.Length)) }
}
Write-Host 'MP_TEST_DONE'
