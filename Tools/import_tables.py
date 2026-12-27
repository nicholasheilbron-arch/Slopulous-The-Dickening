# Loads the CSVs in Content/Data into their DataTables and saves them. Close the editor first, then run (PowerShell):
# & "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "C:\Shaman UE5\Shaman.uproject" -EnablePlugins=PythonScriptPlugin -run=pythonscript "-script=C:/Shaman UE5/Tools/import_tables.py" -unattended -nullrhi -nosplash
# Only some of them: set SHAMAN_TABLES=Spells,Units first.
import os, unreal
content = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir())  # this project's own CSVs
ROWS = {"Vehicles": "/Script/Shaman.VehicleRow", "Levels": "/Script/Shaman.ShamanLevelRow"}
for n in os.environ.get("SHAMAN_TABLES", "Spells,Units,Buildings,Resources,Monuments,Vehicles,Levels").split(","):
    p = "/Game/Data/%s" % n
    if n in ROWS and not unreal.EditorAssetLibrary.does_asset_exist(p):  # a new table
        f = unreal.DataTableFactory()
        f.set_editor_property("struct", unreal.load_object(None, ROWS[n]))
        unreal.AssetToolsHelpers.get_asset_tools().create_asset(n, "/Game/Data", unreal.DataTable, f)
    t = unreal.load_asset(p)
    ok = unreal.DataTableFunctionLibrary.fill_data_table_from_csv_file(t, "%sData/%s.csv" % (content, n))
    saved = ok and unreal.EditorAssetLibrary.save_asset(p, only_if_is_dirty=False)
    unreal.log_warning("TABLE %s import %s saved %s rows %d" % (n, ok, saved, len(unreal.DataTableFunctionLibrary.get_data_table_row_names(t))))
