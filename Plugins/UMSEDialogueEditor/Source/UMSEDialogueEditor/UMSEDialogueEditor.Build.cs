// Copyright Dreamrise Studios. All Rights Reserved.

using UnrealBuildTool;

public class UMSEDialogueEditor : ModuleRules
{
	public UMSEDialogueEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"Slate",
			"SlateCore",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			// SGraphEditor lives in UnrealEd/Public/GraphEditor.h (NOT the GraphEditor module),
			// along with FAssetEditorToolkit, FGraphPanelNodeFactory, FBlueprintEditorUtils
			// and FKismetEditorUtilities.
			"UnrealEd",

			// SGraphNode / SGraphPin / GraphEditorSettings.
			"GraphEditor",

			// FBlueprintEditorModule, for the "Open Blueprint" toolbar action.
			"Kismet",

			"AssetRegistry",
			"ToolMenus",
			"PropertyEditor",
			"ContentBrowser",
			"DeveloperSettings",
			"EditorFramework",
			"ApplicationCore",
			"Projects",
			"ToolWidgets",
		});
	}
}
