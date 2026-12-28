# Lets the enemy tribe play by itself on real planets, headless and much faster than real time, and prints what becomes of its village.
#   & "C:\Shaman UE5\Tools\run_enemy_soak.ps1" -Seeds 1337,1,2,7 -Minutes 25
# The seeds are shared out over -AtOnce Unreal processes (each takes over 2 GB and half a minute to start; a seed takes about
# a second per game minute). The full logs stay in the folder it prints; -Quiet prints only that folder.
# -ForVehicles: trained units before the enemy builds boats and balloons (999: never, to compare; -1: what the tribe has).
# A seed of -9 is level 9 of the game: its own planet and tribes.
# -Watch ShamanUnitBase_7 -WatchFrom 170 follows one unit for 40 seconds: how it moves and what lies in its way.
# -Raids gives the player a small village with -Guards Warriors and tells how every raid on it went; -FirstRaid is the quiet start
# in seconds (-1: what the tribe has), -Army the trained units the enemy starts with, -Tower a guard tower with a Fire Warrior for the player,
# -Braves the Braves that go along for each trained raider (-1: what the tribe has). -FirstRaid 99999: never a raid, to compare.
# Afterwards: git checkout -- Config/DefaultEngine.ini (headless runs rewrite it).
param([int[]]$Seeds = @(1337), [float]$Minutes = 20, [int]$AtOnce = 2, [int]$TimeoutMinutes = 9, [switch]$Quiet, [string]$Watch = "", [int]$WatchFrom = 0,
	[switch]$Raids, [int]$Guards = 3, [float]$FirstRaid = -1, [int]$Army = 0, [switch]$Tower, [float]$Braves = -1, [int]$ForVehicles = -1)
$project = Join-Path (Split-Path $PSScriptRoot) "Shaman.uproject"
$out = Join-Path $env:TEMP ("ShamanSoak\" + (Get-Date -Format "yyyyMMdd-HHmmss"))
New-Item -ItemType Directory -Force $out | Out-Null
"Logs: $out"
$AtOnce = [Math]::Min($AtOnce, $Seeds.Count)
$running = @()
for ($i = 0; $i -lt $AtOnce; $i++) {
	$mine = @(for ($k = $i; $k -lt $Seeds.Count; $k += $AtOnce) { $Seeds[$k] }) -join ","
	$a = "`"$project`" -ExecCmds=`"Automation RunTests ShamanSoak.$(if ($Raids) { 'Raids' } else { 'Enemy' }); Quit`" -unattended -nopause -nosplash -nullrhi -NoSound -SoakSeeds=$mine -SoakMinutes=$Minutes -SoakGuards=$Guards -SoakFirstRaid=$FirstRaid -SoakArmy=$Army -SoakBraves=$Braves -SoakForVehicles=$ForVehicles -SoakTower=$([int][bool]$Tower) $(if ($Watch) { "-SoakWatch=$Watch -SoakWatchFrom=$WatchFrom" }) -TestExit=`"Automation Test Queue Empty`" `"-abslog=$out\$i.log`""
	$running += Start-Process "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $a -PassThru -WindowStyle Hidden
}
$running | Wait-Process -Timeout ($TimeoutMinutes * 60) -ErrorAction SilentlyContinue
$running | Where-Object { -not $_.HasExited } | ForEach-Object { "still running after the time limit: stopped"; $_ | Stop-Process -Force }
if (-not $Quiet) {
	for ($i = 0; $i -lt $AtOnce; $i++) { Get-Content "$out\$i.log" | Where-Object { $_ -match "SOAK seed|SOAK watch|\[Raid\]|Fatal error|Assertion failed" } | ForEach-Object { $_ -replace '^.*?(SOAK|\[Raid\]|Fatal error|Assertion failed)', '$1' } }
}
