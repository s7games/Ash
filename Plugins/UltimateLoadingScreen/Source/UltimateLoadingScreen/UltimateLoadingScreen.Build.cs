// Dreamrise Studios™ is a trade name owned and operated by Encanto Invest spol. s r. o.
// © 2025 Encanto Invest spol. s r. o. All rights reserved.

using UnrealBuildTool;

public class UltimateLoadingScreen : ModuleRules
{
	public UltimateLoadingScreen(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Public surface: the settings object and the subsystem (plus their
		// reflected types) are the only things consumers ever touch.
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"DeveloperSettings", // UDeveloperSettings (public settings header)
		});

		// Implementation-only: the Slate loading widget and its MoviePlayer host.
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",       // SImage/SScaleBox/SBackgroundBlur/SThrobber/SDPIScaler
			"SlateCore",
			"MoviePlayer", // Hosts the widget on the Slate loading thread
		});
	}
}
