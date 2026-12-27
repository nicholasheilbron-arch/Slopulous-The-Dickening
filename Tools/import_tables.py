# Loads the CSVs in Content/Data into their DataTables and saves them. Close the editor first, then run (PowerShell):
# & "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "C:\Shaman UE5\Shaman.uproject" -EnablePlugins=PythonScriptPlugin -run=pythonscript "-script=C:/Shaman UE5/Tools/import_tables.py" -unattended -nullrhi -nosplash
# Only some of them: set SHAMAN_TABLES=Spells,Units first.
import os, unreal
content = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir())  # this project's own CSVs
for n in os.environ.get("SHAMAN_TABLES", "Spells,Units,Buildings,Resources,Monuments").split(","):
    p = "/Game/Data/%s" % n
    t = unreal.load_asset(p)
    ok = unreal.DataTableFunctionLibrary.fill_data_table_from_csv_file(t, "%sData/%s.csv" % (content, n))
    saved = ok and unreal.EditorAssetLibrary.save_asset(p, only_if_is_dirty=False)
    unreal.log_warning("TABLE %s import %s saved %s rows %d" % (n, ok, saved, len(unreal.DataTableFunctionLibrary.get_data_table_row_names(t))))
