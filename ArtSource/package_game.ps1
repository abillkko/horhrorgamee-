# Builds the finished game: Build\Windows\HORHORGAME.exe and Build\HORHORGAME_Windows.zip (send the zip to friends).
# Shipping config, Windows 64-bit. Takes 10-30 minutes the first time.
param([string]$Config = 'Shipping')
$Root = Resolve-Path (Join-Path $PSScriptRoot '..')
$UAT = "$env:USERPROFILE\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat"
$Out = Join-Path $Root 'Build'
# UAT logs inside the project: on some PCs copying the staging manifest out of AppData\Roaming fails
$env:uebp_LogFolder = Join-Path $Root 'Saved\UATLogs'
New-Item -ItemType Directory -Force $env:uebp_LogFolder | Out-Null
# Start clean so files from another config (Development exe, test saves) do not end up in the zip
$OldGame = Join-Path $Out 'Windows'
if (Test-Path $OldGame) { Remove-Item $OldGame -Recurse -Force }
& $UAT BuildCookRun "-project=$Root\HORHORGAME.uproject" -noP4 -platform=Win64 "-clientconfig=$Config" `
    -build -cook -stage -pak -archive "-archivedirectory=$Out" -utf8output -unattended -nocompileeditor
Write-Host "UAT_EXIT $LASTEXITCODE"
if ($LASTEXITCODE -ne 0) { throw 'Packaging failed' }
$Game = Join-Path $Out 'Windows'
$Zip = Join-Path $Out 'HORHORGAME_Windows.zip'
if (Test-Path $Zip) { Remove-Item $Zip -Force }
Compress-Archive -Path (Join-Path $Game '*') -DestinationPath $Zip
Write-Host ("ZIP {0} MB" -f [math]::Round((Get-Item $Zip).Length / 1MB, 1))
Write-Host 'PACKAGE_DONE'
