using UnrealBuildTool;
public class ShamanTarget : TargetRules
{
	public ShamanTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "Shaman" }); // ShamanVoxel parked: Voxel Plugin Free (2021) is UE4-only
	}
}
