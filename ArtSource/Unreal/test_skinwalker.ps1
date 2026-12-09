# Skinwalker checks (screenshots + logs in Saved/AutoShots):
#  sw_monster  - spawns 15 m ahead and charges
#  sw_disguise - spawns 7 m ahead wearing the blue parka
#  sw_drag     - view of the player while being dragged
#  sw_full     - long run: grab -> drag -> taken -> disguise -> restart (read sw_full.log)
param([switch]$SkipFull)
$Shot = Join-Path $PSScriptRoot 'autoshot.ps1'
& $Shot -Shots 'sw_monster:' -Extra '-SkinwalkerTest -AutoShotTime=5.2'
& $Shot -Shots 'sw_disguise:' -Extra '-SkinwalkerTest=disguise -AutoShotTime=7 -AutoShotFaceSkinwalker'
& $Shot -Shots 'sw_drag:' -Extra '-SkinwalkerTest -AutoShotTime=11'
if (-not $SkipFull) { & $Shot -Shots 'sw_full:' -Extra '-SkinwalkerTest -AutoShotTime=48' }
$log = Join-Path $PSScriptRoot '..\..\Saved\AutoShots\sw_full.log'
if (Test-Path $log) { Select-String -Path $log -Pattern 'LogSkinwalker|Player taken|Everyone|LogNavigation.*Error' | ForEach-Object { $_.Line } }
Write-Host 'SKINWALKER_TEST_DONE'
