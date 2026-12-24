# Runs the automation tests headless, one Unreal process per filter, at the same time (two at most: they are heavy).
#   & "C:\Shaman UE5\Tools\run_tests.ps1"                              everything, in two halves
#   & "C:\Shaman UE5\Tools\run_tests.ps1" -Filters "Shaman.Economy"    only these
# Afterwards: git checkout -- Config/DefaultEngine.ini (headless runs rewrite it).
param([string[]]$Filters = @("Shaman.Spells+Shaman.Terrain",
	"Shaman.Planet+Shaman.Defeat+Shaman.Construction+Shaman.Controls+Shaman.Data+Shaman.Economy+Shaman.Input+Shaman.Population+Shaman.Raids+Shaman.Save+Shaman.Settlement+Shaman.Tasks+Shaman.Training+Shaman.Tribes+Shaman.UI+Shaman.Visuals+Shaman.World"))
$project = Join-Path (Split-Path $PSScriptRoot) "Shaman.uproject"
$out = Join-Path $env:TEMP ("ShamanTests\" + (Get-Date -Format "yyyyMMdd-HHmmss"))
New-Item -ItemType Directory -Force $out | Out-Null
$ps = @()
for ($i = 0; $i -lt $Filters.Count; $i++) {
	$a = "`"$project`" -ExecCmds=`"Automation RunTests $($Filters[$i]); Quit`" -unattended -nopause -nosplash -nullrhi -NoSound -TestExit=`"Automation Test Queue Empty`" `"-ReportExportPath=$out\$i`" `"-abslog=$out\$i.log`""
	$ps += Start-Process "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $a -PassThru -WindowStyle Hidden
}
$ps | Wait-Process -Timeout 540
"Logs: $out"
for ($i = 0; $i -lt $Filters.Count; $i++) {
	if (-not (Test-Path "$out\$i\index.json")) { "part ${i}: NO RESULT, see $out\$i.log"; continue }
	$j = Get-Content "$out\$i\index.json" -Raw | ConvertFrom-Json
	"part ${i}: passed $($j.succeeded + $j.succeededWithWarnings) ($($j.succeededWithWarnings) with warnings), failed $($j.failed), not run $($j.notRun)"
	foreach ($t in $j.tests) {
		if ($t.state -ne 'Success') {
			"$($t.state) $($t.fullTestPath)"
			$t.entries | Where-Object { $_.event.type -eq 'Error' } | Select-Object -First 8 | ForEach-Object { "    $($_.event.message)" }
		}
	}
}
