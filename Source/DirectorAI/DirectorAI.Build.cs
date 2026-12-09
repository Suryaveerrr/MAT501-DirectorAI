// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class DirectorAI : ModuleRules
{
	public DirectorAI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"NavigationSystem",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"Niagara",
			"UMG",
			"Slate"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { });

		PublicIncludePaths.AddRange(new string[] {
			"DirectorAI",
			"DirectorAI/Variant_Strategy",
			"DirectorAI/Variant_Strategy/UI",
			"DirectorAI/Variant_TwinStick",
			"DirectorAI/Variant_TwinStick/AI",
			"DirectorAI/Variant_TwinStick/Gameplay",
			"DirectorAI/Variant_TwinStick/UI",
			"DirectorAI/Enemies",
            "DirectorAI/Survivor",
			"DirectorAI/Pickups",
            "DirectorAI/Core"
        });

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
