// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "EditorUndoClient.h"
#include "Model/UMSEDialogueTypes.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "UObject/GCObject.h"

class FUICommandList;
class FUMSEDialogueDocument;
class IDetailsView;
class IStructureDetailsView;
struct FPropertyAndParent;
class SGraphEditor;
class SWidget;
class UBlueprint;
class UEdGraphNode;
class UUMSEDialogueEdGraph;
class UUMSEDialogueGraphNode;

template <typename ItemType> class SListView;

/**
 * Standalone asset editor hosting the dialogue graph.
 *
 * Opened from the Content Browser rather than by double-click, because dialogue
 * assets are Blueprints and double-click must keep opening the Blueprint Editor -
 * the mission dialogues rely on their event graphs.
 */
class UMSEDIALOGUEEDITOR_API FUMSEDialogueEditorToolkit
	: public FAssetEditorToolkit
	, public FEditorUndoClient
	, public FGCObject
{
public:
	static const FName ToolkitAppId;
	static const FName GraphTabId;
	static const FName DetailsTabId;
	static const FName PropertiesTabId;
	static const FName ValidationTabId;

	FUMSEDialogueEditorToolkit();
	virtual ~FUMSEDialogueEditorToolkit() override;

	/** Open the editor for a dialogue Blueprint. */
	void InitDialogueEditor(EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& InitToolkitHost, UBlueprint* InBlueprint);

	//~ Begin FAssetEditorToolkit
	virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
	virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
	virtual FName GetToolkitFName() const override;
	virtual FText GetBaseToolkitName() const override;
	virtual FString GetWorldCentricTabPrefix() const override;
	virtual FLinearColor GetWorldCentricTabColorScale() const override;
	virtual void SaveAsset_Execute() override;
	virtual bool OnRequestClose(EAssetEditorCloseReason InCloseReason) override;
	//~ End FAssetEditorToolkit

	//~ Begin FEditorUndoClient
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;
	//~ End FEditorUndoClient

	//~ Begin FGCObject
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;
	//~ End FGCObject

private:
	// --- Tab factories -------------------------------------------------------
	TSharedRef<SDockTab> SpawnGraphTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnDetailsTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnPropertiesTab(const FSpawnTabArgs& Args);
	TSharedRef<SDockTab> SpawnValidationTab(const FSpawnTabArgs& Args);

	// --- Widget construction -------------------------------------------------
	TSharedRef<SGraphEditor> CreateGraphEditor();
	TSharedRef<SWidget> CreateValidationPanel();
	void BindGraphCommands();
	void ExtendToolbar();
	void FillToolbar(FToolBarBuilder& ToolbarBuilder);

	// --- Graph callbacks -----------------------------------------------------
	void OnSelectionChanged(const TSet<UObject*>& NewSelection);
	void OnNodeTitleCommitted(const FText& NewText, ETextCommit::Type CommitType, UEdGraphNode* Node);
	void OnDocumentChanged(EUMSEDialogueChange Change, FUMSEBranchKey Key);
	void OnBranchPropertyChanged(const FPropertyChangedEvent& PropertyChangedEvent);

	/** Hides the raw branch-link indices; flow is authored by wiring pins instead. */
	bool IsBranchPropertyVisible(const FPropertyAndParent& PropertyAndParent) const;

	/** Hides Branches from the dialogue properties panel; that is what the graph is. */
	bool IsDialoguePropertyVisible(const FPropertyAndParent& PropertyAndParent) const;

	/** Called when a dialogue-level variable is edited on the CDO. */
	void OnDialoguePropertyChanged(const FPropertyChangedEvent& PropertyChangedEvent);

	/** Repoint the properties panel after a recompile replaces the CDO. */
	void RefreshDialoguePropertiesObject();

	// --- Commands ------------------------------------------------------------
	void DeleteSelectedNodes();
	bool CanDeleteNodes() const;
	void DuplicateSelectedNodes();
	bool CanDuplicateNodes() const;
	void SelectAllNodes();

	void OnAutoLayout();
	void OnShowDialogueProperties();
	void OnOpenBlueprintEditor();

	/** Apply the graph to the Blueprint. Shared by Compile, Save and Ctrl+S. */
	bool ApplyToBlueprint(bool bCompile, bool bSavePackage);

	void OnCompile();
	void OnSave();

	/** Compile-status badge, matching the Blueprint editor's vocabulary. */
	FSlateIcon GetCompileIcon() const;
	FText GetCompileTooltip() const;

	/** Re-run validation and refresh the Validation panel. */
	void OnRunValidation();

	/** Mirror validation results onto the nodes as Blueprint-style message bubbles. */
	void PushIssuesToNodes(const TArray<FUMSEDialogueIssue>& Issues);

	/**
	 * Tint the Validation rows belonging to a branch and scroll the first into view.
	 * Pass an unset key to clear the highlight.
	 */
	void HighlightValidationForBranch(const FUMSEBranchKey& Key);

	// --- Helpers -------------------------------------------------------------

	/** Copy NodePosX/Y into the document for any node the user moved. */
	void SyncNodePositionsToDocument();

	/** Rebuild the graph from the document, preserving the current selection. */
	void RebuildGraph();

	/** Centre the graph view on a branch and select it. */
	void FocusOnBranch(const FUMSEBranchKey& Key);

	/** Point the details panel at the currently selected branch. */
	void ShowBranchInDetails(const FUMSEBranchKey& Key);
	void ClearDetails();

	/** Currently selected dialogue node, or nullptr when the selection is not exactly one. */
	UUMSEDialogueGraphNode* GetSingleSelectedNode() const;

	/** Periodic safety net so node drags are never lost - SGraphEditor has no move event. */
	bool HandlePositionSyncTick(float DeltaTime);

	// --- State ---------------------------------------------------------------

	TSharedPtr<FUMSEDialogueDocument> Document;

	/** Transient graph, kept alive via AddReferencedObjects. */
	TObjectPtr<UUMSEDialogueEdGraph> DialogueGraph = nullptr;

	TSharedPtr<SGraphEditor> GraphEditorWidget;
	TSharedPtr<IStructureDetailsView> StructureDetailsView;

	/** Details view over the dialogue CDO, for variables other than Branches. */
	TSharedPtr<IDetailsView> DialoguePropertiesView;
	TSharedPtr<FUICommandList> GraphEditorCommands;

	TArray<TSharedPtr<FUMSEDialogueIssue>> ValidationIssues;
	TSharedPtr<SListView<TSharedPtr<FUMSEDialogueIssue>>> ValidationListView;

	FUMSEBranchKey SelectedBranch;
	bool bHasSelectedBranch = false;

	/** Branch whose Validation rows are tinted; unset when nothing is selected. */
	FUMSEBranchKey HighlightedBranch;

	/**
	 * Set while branches are being added or removed.
	 *
	 * Branch keys are array indices, so a removal renumbers every later branch. Until
	 * the graph has been rebuilt its nodes still carry the old keys, and writing their
	 * positions back would scatter them onto the wrong branches.
	 */
	bool bStructureChanging = false;

	FTSTicker::FDelegateHandle PositionSyncTickHandle;
};
