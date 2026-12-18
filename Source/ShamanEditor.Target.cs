using UnrealBuildTool;
public class ShamanEditorTarget : TargetRules
{
	public ShamanEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "Shaman" }); // ShamanVoxel parked: Voxel Plugin Free (2021) is UE4-only
	}
}
