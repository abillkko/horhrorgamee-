# Checks the packaged game (Build\Windows): main menu screenshot + host/client on this PC.
# Screenshots (packaged game saves to LocalAppData): %LOCALAPPDATA%\HORHORGAME\Saved\AutoShots\pkg_*.png
$Root = Resolve-Path (Join-Path $PSScriptRoot '..')
$Exe = Join-Path $Root 'Build\Windows\HORHORGAME.exe'
# Shipping saves to LocalAppData, Development saves next to the exe
$SavedDirs = @((Join-Path $env:LOCALAPPDATA 'HORHORGAME\Saved'), (Join-Path $Root 'Build\Windows\HORHORGAME\Saved'))
$Shots = $SavedDirs | ForEach-Object { Join-Path $_ 'AutoShots' } | Where-Object { Test-Path $_ }
$common = @('-windowed', '-ResX=960', '-ResY=540', '-nosplash', '-AutoShot')
$menu = Start-Process $Exe -PassThru -ArgumentList ($common + @('-ShowMenu', '-AutoShotName=pkg_menu', '-AutoShotTime=8'))
$null = $menu.WaitForExit(120000)
Write-Host "MENU exit $($menu.ExitCode)"
$server = Start-Process $Exe -PassThru -ArgumentList (@('/Game/Maps/L_Mountain?listen') + $common + @('-StartInCar', '-AutoShotName=pkg_server', '-AutoShotTime=22', '-AutoDrive'))
Start-Sleep -Seconds 8
$client = Start-Process $Exe -PassThru -ArgumentList (@('127.0.0.1') + $common + @('-AutoShotName=pkg_client', '-AutoShotTime=10'))
$null = $client.WaitForExit(120000)
$null = $server.WaitForExit(120000)
Write-Host "SERVER exit $($server.ExitCode) CLIENT exit $($client.ExitCode)"
Get-ChildItem $Shots -Filter 'pkg_*.png' | ForEach-Object { Write-Host "$($_.Name) $($_.LastWriteTime)" }
# Development builds write logs (Shipping does not)
foreach ($Logs in ($SavedDirs | ForEach-Object { Join-Path $_ 'Logs' } | Where-Object { Test-Path $_ })) {
    Get-ChildItem $Logs -Filter '*.log' | Sort-Object LastWriteTime -Descending | Select-Object -First 2 | ForEach-Object {
        Write-Host "--- $($_.Name)"
        Select-String -Path $_.FullName -Pattern 'Welcomed|NetworkFailure|TravelFailure|Listening|seated in car|sat in seat|LogNet: Error|Browse:' |
            Select-Object -First 12 | ForEach-Object { $_.Line.Substring(0, [Math]::Min(220, $_.Line.Length)) }
    }
}
Write-Host 'PKG_TEST_DONE'
