using UnrealBuildTool;

public class CVarExtractor : ModuleRules
{
	public CVarExtractor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"Json"
		});
	}
}
