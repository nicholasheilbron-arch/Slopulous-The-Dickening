# Loads the pictures Tools/make_spell_icons.ps1 drew (Saved/SpellIcons) as Content/UI/Spells/T_Spell_*. Editor closed (PowerShell):
# & "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "C:\Shaman UE5\Shaman.uproject" -EnablePlugins=PythonScriptPlugin -run=pythonscript "-script=C:/Shaman UE5/Tools/import_spell_icons.py" -unattended -nullrhi -nosplash
import glob, os, unreal
folder = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "SpellIcons")
for png in sorted(glob.glob(os.path.join(folder, "T_Spell_*.png"))):
    task = unreal.AssetImportTask()
    for k, v in dict(filename=png, destination_path="/Game/UI/Spells", automated=True, replace_existing=True, save=False).items():
        task.set_editor_property(k, v)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    path = "/Game/UI/Spells/" + os.path.splitext(os.path.basename(png))[0]
    t = unreal.load_asset(path)
    t.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
    t.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)  # drawn at about a third of its size
    t.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    t.set_editor_property("never_stream", True)
    unreal.log_warning("ICON %s saved %s" % (path, unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False)))
