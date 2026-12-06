using UnrealBuildTool;

public class VRoidImporterEditor : ModuleRules
{
	public VRoidImporterEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AnimGraph",
			"AnimGraphRuntime",
			"BlueprintGraph",
			"UnrealEd",
			"DeveloperSettings",
			"VRoidImporterRuntime"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore",
			"EditorStyle",
			"InputCore",
			"PropertyEditor",
			"AdvancedPreviewScene",
			"MainFrame",
			"AssetRegistry",
			"AssetTools",
			"ContentBrowser",
			"Json",
			"ImageWrapper",
			"MeshUtilitiesCommon",
			"Kismet",
			"KismetCompiler",
			"Projects"
		});

		// IMeshUtilities is used through its interface only.
		PrivateIncludePathModuleNames.Add("MeshUtilities");
		DynamicallyLoadedModuleNames.Add("MeshUtilities");
	}
}
