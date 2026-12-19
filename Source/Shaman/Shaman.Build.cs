using UnrealBuildTool;
public class Shaman : ModuleRules
{
	public Shaman(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "InputCore",
			"AIModule", "NavigationSystem", "GameplayTags", "ProceduralMeshComponent", "AssetRegistry",
			"CascadeRuntime", // UE 5.9: UParticleSystem moved out of Engine into the Cascade plugin
			"EnhancedInput" // F3: input actions and mapping contexts (Player/ShamanInputConfig)
		});
	}
}
