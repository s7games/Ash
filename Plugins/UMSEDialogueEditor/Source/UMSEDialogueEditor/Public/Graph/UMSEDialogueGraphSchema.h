// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphSchema.h"
#include "UMSEDialogueCompat.h"
#include "UMSEDialogueGraphSchema.generated.h"

/** Right-click action that creates a new dialogue branch. */
USTRUCT()
struct UMSEDIALOGUEEDITOR_API FUMSEDialogueSchemaAction_NewBranch : public FEdGraphSchemaAction
{
	GENERATED_BODY()

	FUMSEDialogueSchemaAction_NewBranch() = default;

	FUMSEDialogueSchemaAction_NewBranch(FText InNodeCategory, FText InMenuDesc, FText InToolTip, int32 InGrouping)
		: FEdGraphSchemaAction(MoveTemp(InNodeCategory), MoveTemp(InMenuDesc), MoveTemp(InToolTip), InGrouping)
	{
	}

	static FName StaticGetTypeId()
	{
		static FName Type(TEXT("FUMSEDialogueSchemaAction_NewBranch"));
		return Type;
	}

	virtual FName GetTypeId() const override { return StaticGetTypeId(); }

	virtual UEdGraphNode* PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin, UMSE_GRAPH_LOCATION_ARG Location, bool bSelectNewNode = true) override;

	/** Index into UUMSEDialogueEditorSettings::BranchPresets, or INDEX_NONE for a blank branch. */
	UPROPERTY()
	int32 PresetIndex = INDEX_NONE;
};

/**
 * Connection rules for the dialogue graph.
 *
 * The schema is the single place where graph edits are written back into the
 * document, so a link made by dragging, by the context menu, or by an undo all take
 * the same path.
 */
UCLASS()
class UMSEDIALOGUEEDITOR_API UUMSEDialogueGraphSchema : public UEdGraphSchema
{
	GENERATED_BODY()

public:
	//~ Begin UEdGraphSchema
	virtual void GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const override;
	virtual const FPinConnectionResponse CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const override;
	virtual bool TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const override;
	virtual void BreakPinLinks(UEdGraphPin& TargetPin, bool bSendsNodeNotifcation) const override;
	virtual void BreakSinglePinLink(UEdGraphPin* SourcePin, UEdGraphPin* TargetPin) const override;
	virtual void BreakNodeLinks(UEdGraphNode& TargetNode) const override;
	/**
	 * Critical for responsiveness.
	 *
	 * The base UEdGraphSchema returns true, which makes SGraphPanel purge and rebuild
	 * every node widget on any notification - the whole graph visibly blinks each time
	 * a reply is added or a value edited. UEdGraphSchema_K2 returns false for exactly
	 * this reason, which is why Blueprint graphs update smoothly.
	 */
	virtual bool ShouldAlwaysPurgeOnModification() const override { return false; }

	virtual FLinearColor GetPinTypeColor(const FEdGraphPinType& PinType) const override;
	virtual void GetContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const override;

	/**
	 * Required. Without this the graph panel has no policy to draw connections with
	 * and no wires are rendered at all.
	 */
	virtual FConnectionDrawingPolicy* CreateConnectionDrawingPolicy(
		int32 InBackLayerID,
		int32 InFrontLayerID,
		float InZoomFactor,
		const FSlateRect& InClippingRect,
		FSlateWindowElementList& InDrawElements,
		UEdGraph* InGraphObj) const override;
	//~ End UEdGraphSchema

	/**
	 * Write an output pin's current connection into the document.
	 *
	 * Called after any operation that can change links. No-op while the graph is
	 * rebuilding itself, so programmatic pin changes are not treated as user edits.
	 */
	static void SyncOutputPinToDocument(UEdGraphPin* Pin);
};
