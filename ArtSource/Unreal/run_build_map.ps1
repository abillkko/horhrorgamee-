# Rebuilds L_Mountain from ArtSource/Export (the Unreal editor window must be closed).
# Runs the editor off-screen and retries if it crashes (D3D12 startup crashes happen on this PC).
$Engine = 'C:\Users\TECHNOLAB 2\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe'
$Root = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$Project = Join-Path $Root 'HORHORGAME.uproject'
$Script = Join-Path $PSScriptRoot 'build_map.py'
$Log = Join-Path $Root 'Saved\build_map_editor.log'
$Result = Join-Path $Root 'Saved\build_map_result.txt'

for ($attempt = 1; $attempt -le 3; $attempt++) {
    Remove-Item $Result -ErrorAction SilentlyContinue
    $p = Start-Process $Engine -ArgumentList "`"$Project`"", "-ExecutePythonScript=`"$Script`"", '-unattended', '-nosplash', '-nopause', '-RenderOffscreen', "-abslog=`"$Log`"" -PassThru
    $p.WaitForExit()
    Write-Host "EDITOR_EXIT $($p.ExitCode) (attempt $attempt)"
    if (Test-Path $Result) { break }
}
Get-Content $Result -ErrorAction SilentlyContinue
