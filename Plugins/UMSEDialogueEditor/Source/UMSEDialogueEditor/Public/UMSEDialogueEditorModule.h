// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "UObject/TopLevelAssetPath.h"

// FGraphPanelNodeFactory is declared as a struct in EdGraphUtilities.h.
struct FGraphPanelNodeFactory;
struct FAssetData;
class UBlueprint;

class FUMSEDialogueEditorModule : public IModuleInterface
{
public:
	//~ Begin IModuleInterface
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
	//~ End IModuleInterface

	/** Open the dialogue graph editor for a dialogue Blueprint. */
	static void OpenDialogueEditor(UBlueprint* Blueprint);

	/** True when Blueprint derives from the configured dialogue base class. */
	static bool IsDialogueBlueprint(const UBlueprint* Blueprint);

	/**
	 * Every Blueprint class deriving from the configured dialogue base, resolved
	 * through the asset registry so no assets need to be loaded.
	 */
	static void GetDialogueClassPaths(TSet<FTopLevelAssetPath>& OutPaths);

	/** True when AssetData names a dialogue Blueprint, without loading it. */
	static bool IsDialogueAsset(const FAssetData& AssetData, const TSet<FTopLevelAssetPath>& DialogueClassPaths);

private:
	void RegisterMenus();

	TSharedPtr<FGraphPanelNodeFactory> NodeFactory;
};
