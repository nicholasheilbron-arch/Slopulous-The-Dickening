using UnrealBuildTool;
public class Shaman : ModuleRules
{
	public Shaman(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "RenderCore", "InputCore",
			"AIModule", "NavigationSystem", "GameplayTags", "ProceduralMeshComponent", "AssetRegistry",
			"Niagara", // F4: spell VFX are Niagara systems (spawned only through ShamanVisuals::SpawnFX)
			"EnhancedInput" // F3: input actions and mapping contexts (Player/ShamanInputConfig)
		});
	}
}
