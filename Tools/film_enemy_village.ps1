# Runs PlanetTest with the enemy awake, off screen but really drawn, as fast as the computer can, and takes a picture of the enemy
# village every -Every game seconds. The game steps 1/20 s a frame, so a long game takes much less time than playing it.
#   & "C:\Shaman UE5\Tools\film_enemy_village.ps1" -Every 120 -Shots 10 -Seed 1337
# With -Raid: a raid on the player instead, as seen in RTS mode with the HUD (-Every 6 -Shots 10).
# With -Raid -By Boat (or Balloon): they come in those.
# With -Levels: one picture of Warriors, Fire Warriors and Preachers of levels 1 to 3. With -Monument: one of the nearest monument and its incense. With -Boats: one boat boarding another. With -Balloons: balloons of levels 1 to 3.
# -Map BattlePlanet: that map (its Red Tribe). -Level 3: a level of the game (Levels.csv), on its own planet.
# Prints the frame time at every picture and the folder with the pictures.
# Afterwards: git checkout -- Config/DefaultEngine.ini (it may have been rewritten).
param([int]$Every = 120, [int]$Shots = 10, [int]$Seed = 1337, [int]$TimeoutMinutes = 9, [switch]$Raid, [switch]$Levels, [switch]$Monument, [switch]$Boats, [switch]$Balloons, [string]$By = "", [string]$Map = "PlanetTest", [int]$Level = 0)
$command = if ($Raid) { "ShamanFilmRaid" } else { "ShamanFilmVillage" }
$what = if ($Levels) { "ShamanShowLevels 0 1" } elseif ($Monument) { "ShamanShowMonument 1" } elseif ($Balloons) { "ShamanShowBalloons 1" } elseif ($Boats) { "ShamanShowBoats 3 2 1" } else { "$command $Every $Shots $(if ($Raid -and $By) { "$By 2" })".Trim() }
$world = if ($Level) { "Level=$Level" } else { "Seed=$Seed" }
$root = Split-Path $PSScriptRoot
$out = Join-Path $env:TEMP ("ShamanFilm\" + (Get-Date -Format "yyyyMMdd-HHmmss"))
New-Item -ItemType Directory -Force $out | Out-Null
$began = Get-Date
$a = "`"$root\Shaman.uproject`" `"/Game/Maps/$($Map)?$world`" -game -RenderOffscreen -ResX=1600 -ResY=900 -benchmark -fps=20 -nosplash -unattended -NoSound -ExecCmds=`"$what`" `"-abslog=$out\film.log`""
$p = Start-Process "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" $a -PassThru -WindowStyle Hidden
$p | Wait-Process -Timeout ($TimeoutMinutes * 60) -ErrorAction SilentlyContinue
if (-not $p.HasExited) { "still running after the time limit: stopped"; $p | Stop-Process -Force }
Get-ChildItem "$root\Saved\Screenshots" -Recurse -Filter "Village_*.png" -ErrorAction SilentlyContinue | Where-Object { $_.LastWriteTime -ge $began } | Move-Item -Destination $out
Get-Content "$out\film.log" | Where-Object { $_ -match "FILM shot|Fatal error|Assertion failed" } | ForEach-Object { $_ -replace '^.*?(FILM|Fatal error|Assertion failed)', '$1' }
"Pictures: $out"
Get-ChildItem $out -Filter *.png | ForEach-Object { $_.Name }
