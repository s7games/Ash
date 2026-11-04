// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "SGraphNode.h"

class UUMSEDialogueGraphNode;

/**
 * Node visuals: speaker name and branch key in the title, a spoken-text preview in
 * the body, and one output pin per reply plus a timeout pin.
 *
 * All text is bound to delegates rather than baked in at construction, so edits made
 * in the details panel show up on the node without a graph rebuild.
 */
class UMSEDIALOGUEEDITOR_API SUMSEDialogueGraphNode : public SGraphNode
{
public:
	SLATE_BEGIN_ARGS(SUMSEDialogueGraphNode) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UUMSEDialogueGraphNode* InNode);

	//~ Begin SGraphNode
	virtual void UpdateGraphNode() override;
	virtual void CreatePinWidgets() override;
	virtual void AddPin(const TSharedRef<SGraphPin>& PinToAdd) override;

	/** Shows the real validation text rather than the generic "WARNING!" label. */
	virtual void UpdateErrorInfo() override;

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	//~ End SGraphNode

private:
	UUMSEDialogueGraphNode* GetDialogueNode() const;

	/** "+ Add Answer" under the output pins. */
	FReply OnAddAnswerClicked();

	/** Last message pushed into the bubble, so Tick only refreshes on a real change. */
	FString CachedNodeMessage;
	bool bCachedHasMessage = false;

	FText GetSpeakerName() const;
	FText GetBranchKeyLabel() const;
	FText GetSpokenTextPreview() const;
	EVisibility GetPreviewVisibility() const;

	/** Visible only on the entry node. */
	EVisibility GetStartIconVisibility() const;
	FSlateColor GetTitleBackgroundColor() const;
};
