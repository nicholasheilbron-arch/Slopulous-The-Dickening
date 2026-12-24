# Loads the CSVs in Content/Data into their DataTables and saves them. Close the editor first, then run (PowerShell):
# & "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "C:\Shaman UE5\Shaman.uproject" -EnablePlugins=PythonScriptPlugin -run=pythonscript "-script=C:/Shaman UE5/Tools/import_tables.py" -unattended -nullrhi -nosplash
import unreal
for n in ["Spells","Units","Buildings","Resources"]:
    p = "/Game/Data/%s" % n
    t = unreal.load_asset(p)
    ok = unreal.DataTableFunctionLibrary.fill_data_table_from_csv_file(t, r"C:/Shaman UE5/Content/Data/%s.csv" % n)
    saved = ok and unreal.EditorAssetLibrary.save_asset(p, only_if_is_dirty=False)
    unreal.log_warning("TABLE %s import %s saved %s rows %d" % (n, ok, saved, len(unreal.DataTableFunctionLibrary.get_data_table_row_names(t))))
