# Car tests.
# 1) car_drive: one player starts in the driver seat and drives by itself (-AutoDrive).
# 2) car_server/car_client: the host stays outside, the client drives (client-side car simulation),
#    the host must see the car move. Screenshots in Saved/AutoShots.
$Engine = 'C:\Users\TECHNOLAB 2\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
$Root = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$Project = Join-Path $Root 'HORHORGAME.uproject'
$Out = Join-Path $Root 'Saved\AutoShots'
& (Join-Path $PSScriptRoot 'autoshot.ps1') -Shots @('car_drive:') -Extra '-StartInCar -AutoDrive -AutoShotTime=10'
Select-String -Path "$Out\car_drive.log" -Pattern 'sat in seat|Car \(' | ForEach-Object { $_.Line.Substring(0, [Math]::Min(200, $_.Line.Length)) }

$common = @('-game', '-windowed', '-ResX=960', '-ResY=540', '-nosplash', '-AutoShot')
$server = Start-Process $Engine -PassThru -ArgumentList (@("`"$Project`"", '/Game/Maps/L_Mountain?listen') + $common +
    @('-AutoShotName=car_server', '-AutoShotTime=20', '-StartInCar', '-CarTestClientDrives', '-AutoShotFaceCar', "-abslog=`"$Out\car_server.log`""))
Start-Sleep -Seconds 8
$client = Start-Process $Engine -PassThru -ArgumentList (@("`"$Project`"", '127.0.0.1') + $common +
    @('-AutoShotName=car_client', '-AutoShotTime=10', '-AutoDrive', "-abslog=`"$Out\car_client.log`""))
$null = $client.WaitForExit(240000)
$null = $server.WaitForExit(240000)
Write-Host "SERVER exit $($server.ExitCode) CLIENT exit $($client.ExitCode)"
foreach ($n in 'car_server', 'car_client') {
    Write-Host "--- $n"
    Select-String -Path "$Out\$n.log" -Pattern 'sat in seat|Car \(|Welcomed' | ForEach-Object { $_.Line.Substring(0, [Math]::Min(200, $_.Line.Length)) }
}
# 3) car_pass_*: the host drives (-AutoDrive), the client sits as a passenger and must ride along
$server = Start-Process $Engine -PassThru -ArgumentList (@("`"$Project`"", '/Game/Maps/L_Mountain?listen') + $common +
    @('-AutoShotName=car_pass_server', '-AutoShotTime=22', '-StartInCar', '-AutoDrive', "-abslog=`"$Out\car_pass_server.log`""))
Start-Sleep -Seconds 8
$client = Start-Process $Engine -PassThru -ArgumentList (@("`"$Project`"", '127.0.0.1') + $common +
    @('-AutoShotName=car_pass_client', '-AutoShotTime=10', "-abslog=`"$Out\car_pass_client.log`""))
$null = $client.WaitForExit(240000)
$null = $server.WaitForExit(240000)
foreach ($n in 'car_pass_server', 'car_pass_client') {
    Write-Host "--- $n"
    Select-String -Path "$Out\$n.log" -Pattern 'sat in seat|seated in car|Car \(' | ForEach-Object { $_.Line.Substring(0, [Math]::Min(200, $_.Line.Length)) }
}
& (Join-Path $PSScriptRoot 'autoshot.ps1') -Shots @('menu:') -Extra '-ShowMenu -AutoShotTime=6'
Select-String -Path "$Out\menu.log" -Pattern 'Menu shown' | ForEach-Object { $_.Line.Substring(0, [Math]::Min(200, $_.Line.Length)) }
Write-Host 'CAR_TEST_DONE'