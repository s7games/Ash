// Copyright Dreamrise Studios. All Rights Reserved.

#include "UMSEDialogueEditorModule.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Blueprint/BlueprintSupport.h"
#include "ContentBrowserMenuContexts.h"
#include "EdGraphUtilities.h"
#include "Engine/Blueprint.h"
#include "Graph/UMSEDialogueGraphNode.h"
#include "Slate/SUMSEDialogueGraphNode.h"
#include "Styling/AppStyle.h"
#include "ToolMenus.h"
#include "Toolkit/UMSEDialogueEditorToolkit.h"
#include "UMSEDialogueEditorLog.h"
#include "UMSEDialogueEditorSettings.h"

#define LOCTEXT_NAMESPACE "UMSEDialogueEditorModule"

DEFINE_LOG_CATEGORY(LogUMSEDialogueEditor);

IMPLEMENT_MODULE(FUMSEDialogueEditorModule, UMSEDialogueEditor)

/**
 * Resolved through the asset registry rather than by loading assets, because the
 * Content Browser context menu is built on right-click and must not force a load of
 * everything the user has selected.
 */
void FUMSEDialogueEditorModule::GetDialogueClassPaths(TSet<FTopLevelAssetPath>& OutPaths)
{
	OutPaths.Reset();

	const FSoftClassPath& BaseClassPath = UUMSEDialogueEditorSettings::Get().DialogueBaseClass;
	if (BaseClassPath.IsNull())
	{
		return;
	}

	const FTopLevelAssetPath BasePath(BaseClassPath.ToString());
	if (!BasePath.IsValid())
	{
		return;
	}

	const IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
	if (!AssetRegistry)
	{
		return;
	}

	TArray<FTopLevelAssetPath> Roots;
	Roots.Add(BasePath);

	AssetRegistry->GetDerivedClassNames(Roots, TSet<FTopLevelAssetPath>(), OutPaths);

	// GetDerivedClassNames does not guarantee the root is included.
	OutPaths.Add(BasePath);
}

bool FUMSEDialogueEditorModule::IsDialogueAsset(const FAssetData& AssetData, const TSet<FTopLevelAssetPath>& DialogueClassPaths)
{
	if (DialogueClassPaths.Num() == 0)
	{
		return false;
	}

	// Blueprint assets advertise the class they generate; that is what the
	// derived-class set is keyed by.
	FString GeneratedClassPath;
	if (!AssetData.GetTagValue(FBlueprintTags::GeneratedClassPath, GeneratedClassPath))
	{
		return false;
	}

	return DialogueClassPaths.Contains(FTopLevelAssetPath(GeneratedClassPath));
}

/** Supplies the custom Slate widget for dialogue branch nodes. */
class FUMSEDialogueNodeFactory : public FGraphPanelNodeFactory
{
public:
	virtual TSharedPtr<SGraphNode> CreateNode(UEdGraphNode* Node) const override
	{
		if (UUMSEDialogueGraphNode* DialogueNode = Cast<UUMSEDialogueGraphNode>(Node))
		{
			return SNew(SUMSEDialogueGraphNode, DialogueNode);
		}

		return nullptr;
	}
};

void FUMSEDialogueEditorModule::StartupModule()
{
	NodeFactory = MakeShared<FUMSEDialogueNodeFactory>();
	FEdGraphUtilities::RegisterVisualNodeFactory(NodeFactory);

	// Defer menu registration until ToolMenus is ready, which is the supported way
	// to extend menus regardless of module load order.
	UToolMenus::RegisterStartupCallback(
		FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FUMSEDialogueEditorModule::RegisterMenus));
}

void FUMSEDialogueEditorModule::ShutdownModule()
{
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);

	if (NodeFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualNodeFactory(NodeFactory);
		NodeFactory.Reset();
	}
}

void FUMSEDialogueEditorModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(TEXT("ContentBrowser.AssetContextMenu.Blueprint"));
	if (!Menu)
	{
		return;
	}

	FToolMenuSection& Section = Menu->FindOrAddSection(TEXT("GetAssetActions"));

	Section.AddDynamicEntry(TEXT("UMSEDialogueEditorEntry"),
		FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& InSection)
		{
			const UContentBrowserAssetContextMenuContext* Context =
				InSection.FindContext<UContentBrowserAssetContextMenuContext>();

			if (!Context)
			{
				return;
			}

			TSet<FTopLevelAssetPath> DialogueClassPaths;
			FUMSEDialogueEditorModule::GetDialogueClassPaths(DialogueClassPaths);

			const bool bAnyDialogue = Context->SelectedAssets.ContainsByPredicate(
				[&DialogueClassPaths](const FAssetData& AssetData)
				{
					return FUMSEDialogueEditorModule::IsDialogueAsset(AssetData, DialogueClassPaths);
				});

			if (!bAnyDialogue)
			{
				return;
			}

			InSection.AddMenuEntry(
				TEXT("EditDialogueGraph"),
				LOCTEXT("EditDialogueGraph", "Edit Dialogue Graph"),
				LOCTEXT("EditDialogueGraphTooltip", "Open this dialogue's branches as a node graph."),
				FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.EventGraph_16x"),
				FUIAction(FExecuteAction::CreateLambda([Context]()
				{
					// The context object outlives the menu it belongs to, so capturing
					// it here is the pattern the engine's own asset menus use.
					TSet<FTopLevelAssetPath> DialogueClassPaths;
					FUMSEDialogueEditorModule::GetDialogueClassPaths(DialogueClassPaths);

					const TArray<UBlueprint*> Blueprints = Context->LoadSelectedObjectsIf<UBlueprint>(
						[&DialogueClassPaths](const FAssetData& AssetData)
						{
							return FUMSEDialogueEditorModule::IsDialogueAsset(AssetData, DialogueClassPaths);
						});

					for (UBlueprint* DialogueBlueprint : Blueprints)
					{
						FUMSEDialogueEditorModule::OpenDialogueEditor(DialogueBlueprint);
					}
				})));
		}));
}

bool FUMSEDialogueEditorModule::IsDialogueBlueprint(const UBlueprint* Blueprint)
{
	if (!Blueprint || !Blueprint->GeneratedClass)
	{
		return false;
	}

	const UClass* BaseClass = UUMSEDialogueEditorSettings::Get().DialogueBaseClass.ResolveClass();
	if (!BaseClass)
	{
		BaseClass = UUMSEDialogueEditorSettings::Get().DialogueBaseClass.TryLoadClass<UObject>();
	}

	return BaseClass != nullptr && Blueprint->GeneratedClass->IsChildOf(BaseClass);
}

void FUMSEDialogueEditorModule::OpenDialogueEditor(UBlueprint* Blueprint)
{
	if (!Blueprint)
	{
		return;
	}

	if (!IsDialogueBlueprint(Blueprint))
	{
		UE_LOG(LogUMSEDialogueEditor, Warning,
			TEXT("'%s' does not derive from the configured dialogue base class."), *Blueprint->GetName());
		return;
	}

	// The toolkit registers itself with the asset editor subsystem inside
	// InitAssetEditor, which is what keeps it alive from here on.
	const TSharedRef<FUMSEDialogueEditorToolkit> Toolkit = MakeShared<FUMSEDialogueEditorToolkit>();
	Toolkit->InitDialogueEditor(EToolkitMode::Standalone, TSharedPtr<IToolkitHost>(), Blueprint);
}

#undef LOCTEXT_NAMESPACE
