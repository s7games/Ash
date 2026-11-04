// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphNode.h"
#include "Model/UMSEDialogueTypes.h"
#include "UMSEDialogueGraphNode.generated.h"

class FUMSEDialogueDocument;
class UUMSEDialogueEdGraph;

/** Pin categories used by the dialogue schema. */
namespace UMSEDialoguePinCategory
{
	/** Every link in a dialogue graph is branch-to-branch. */
	UMSEDIALOGUEEDITOR_API extern const FName Branch;
}

/**
 * Distinguishes what a pin means, so pins and wires can be coloured by role.
 *
 * Carried on the pin's sub-category rather than in the widget, so the schema and the
 * connection drawing policy both read the same source.
 */
namespace UMSEDialoguePinSubCategory
{
	UMSEDIALOGUEEDITOR_API extern const FName Input;
	UMSEDIALOGUEEDITOR_API extern const FName Reply;
	UMSEDIALOGUEEDITOR_API extern const FName Timeout;
	UMSEDIALOGUEEDITOR_API extern const FName Continue;
}

/** One palette shared by pins and their wires, so the two can never disagree. */
namespace UMSEDialoguePinColors
{
	/** Player reply: neutral blue. */
	UMSEDIALOGUEEDITOR_API extern const FLinearColor Reply;

	/** Timeout: red - the conversation moves on because the player did not answer. */
	UMSEDIALOGUEEDITOR_API extern const FLinearColor Timeout;

	/** Continue: green - the line simply carries on. */
	UMSEDIALOGUEEDITOR_API extern const FLinearColor Continue;

	/** Incoming pin. */
	UMSEDIALOGUEEDITOR_API extern const FLinearColor Input;
}

/** Stable pin names, so links survive a pin rebuild. */
namespace UMSEDialoguePinNames
{
	UMSEDIALOGUEEDITOR_API extern const FName Input;
	UMSEDIALOGUEEDITOR_API extern const FName Timeout;

	/** Output pin name for a reply at the given index. */
	UMSEDIALOGUEEDITOR_API FName MakeReplyPinName(int32 ReplyIndex);

	/** @return reply index encoded in PinName, or INDEX_NONE if it is not a reply pin. */
	UMSEDIALOGUEEDITOR_API int32 ParseReplyPinName(FName PinName);
}

/**
 * One dialogue branch as a graph node.
 *
 * The node deliberately stores nothing but its key. All display and link data is
 * read live from the document, so there is exactly one source of truth and no
 * possibility of the graph and the branch map disagreeing.
 */
UCLASS()
class UMSEDIALOGUEEDITOR_API UUMSEDialogueGraphNode : public UEdGraphNode
{
	GENERATED_BODY()

public:
	/** Which branch in the document this node represents. */
	UPROPERTY()
	FUMSEBranchKey BranchKey;

	//~ Begin UEdGraphNode
	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual bool CanUserDeleteNode() const override;
	virtual bool CanDuplicateNode() const override;
	virtual void GetNodeContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const override;
	//~ End UEdGraphNode

	/** Owning dialogue graph, or nullptr if this node is orphaned. */
	UUMSEDialogueEdGraph* GetDialogueGraph() const;

	/** Document backing this node, or nullptr. */
	TSharedPtr<FUMSEDialogueDocument> GetDocument() const;

	/** True when this node is the dialogue's entry branch. */
	bool IsEntryNode() const;

	// --- Display helpers used by the Slate node ------------------------------

	FText GetSpeakerName() const;
	FText GetSpokenTextPreview() const;
	FText GetBranchKeyLabel() const;
	int32 GetReplyCount() const;
	FText GetReplyText(int32 ReplyIndex) const;
	bool HasTimeout() const;

	/**
	 * True when this branch has no player replies, so its ReplyTimeout::NextBranch
	 * acts as a plain "continue" rather than a timeout.
	 */
	bool IsContinueBranch() const;

	/** True when this branch exposes a Continue / On Timeout pin at all. */
	bool HasFallthroughPin() const;

	/** Rebuild pins from the current reply count, preserving existing connections. */
	void SynchronizePins();

	/**
	 * True when the pins no longer match the branch data - either the reply count
	 * changed, or the second pin's role flipped between Continue and On Timeout.
	 */
	bool ArePinsOutOfDate() const;

	/** Copy NodePosX/Y into the document. */
	void PushPositionToDocument() const;

	/** Move the node to the position stored in the document. */
	void PullPositionFromDocument();
};
