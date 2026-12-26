# Makes the map BattlePlanet: a copy of PlanetTest that plays AShamanBattlePlanetGameMode. Run (PowerShell, editor closed):
# & "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "C:\Shaman UE5\Shaman.uproject" -EnablePlugins=PythonScriptPlugin -run=pythonscript "-script=C:/Shaman UE5/Tools/make_battle_map.py" -unattended -nosplash
import unreal

SOURCE, TARGET = "/Game/Maps/PlanetTest", "/Game/Maps/BattlePlanet"
assert not unreal.EditorAssetLibrary.does_asset_exist(TARGET), "there is one already"
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
assert levels.new_level_from_template(TARGET, SOURCE)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
settings = world.get_world_settings()
unreal.log_warning("BATTLEMAP before: %s" % settings.get_editor_property("default_game_mode"))
settings.set_editor_property("default_game_mode", unreal.load_class(None, "/Script/Shaman.ShamanBattlePlanetGameMode"))
ok = levels.save_current_level()
unreal.log_warning("BATTLEMAP saved %s: %s plays %s" % (ok, world.get_path_name(), settings.get_editor_property("default_game_mode")))
