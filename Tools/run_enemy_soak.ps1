# Lets the enemy tribe play by itself on real planets, headless and much faster than real time, and prints what becomes of its village.
#   & "C:\Shaman UE5\Tools\run_enemy_soak.ps1" -Seeds 1337,1,2,7 -Minutes 25
# The seeds are shared out over -AtOnce Unreal processes (each takes over 2 GB and half a minute to start; a seed takes about
# a second per game minute). The full logs stay in the folder it prints; -Quiet prints only that folder.
# -Watch ShamanUnitBase_7 -WatchFrom 170 follows one unit for 40 seconds: how it moves and what lies in its way.
# Afterwards: git checkout -- Config/DefaultEngine.ini (headless runs rewrite it).
param([int[]]$Seeds = @(1337), [float]$Minutes = 20, [int]$AtOnce = 2, [int]$TimeoutMinutes = 9, [switch]$Quiet, [string]$Watch = "", [int]$WatchFrom = 0)
$project = Join-Path (Split-Path $PSScriptRoot) "Shaman.uproject"
$out = Join-Path $env:TEMP ("ShamanSoak\" + (Get-Date -Format "yyyyMMdd-HHmmss"))
New-Item -ItemType Directory -Force $out | Out-Null
"Logs: $out"
$AtOnce = [Math]::Min($AtOnce, $Seeds.Count)
$running = @()
for ($i = 0; $i -lt $AtOnce; $i++) {
	$mine = @(for ($k = $i; $k -lt $Seeds.Count; $k += $AtOnce) { $Seeds[$k] }) -join ","
	$a = "`"$project`" -ExecCmds=`"Automation RunTests ShamanSoak.Enemy; Quit`" -unattended -nopause -nosplash -nullrhi -NoSound -SoakSeeds=$mine -SoakMinutes=$Minutes $(if ($Watch) { "-SoakWatch=$Watch -SoakWatchFrom=$WatchFrom" }) -TestExit=`"Automation Test Queue Empty`" `"-abslog=$out\$i.log`""
	$running += Start-Process "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $a -PassThru -WindowStyle Hidden
}
$running | Wait-Process -Timeout ($TimeoutMinutes * 60) -ErrorAction SilentlyContinue
$running | Where-Object { -not $_.HasExited } | ForEach-Object { "still running after the time limit: stopped"; $_ | Stop-Process -Force }
if (-not $Quiet) {
	for ($i = 0; $i -lt $AtOnce; $i++) { Get-Content "$out\$i.log" | Where-Object { $_ -match "SOAK seed|SOAK watch|Fatal error|Assertion failed" } | ForEach-Object { $_ -replace '^.*?(SOAK|Fatal error|Assertion failed)', '$1' } }
}
