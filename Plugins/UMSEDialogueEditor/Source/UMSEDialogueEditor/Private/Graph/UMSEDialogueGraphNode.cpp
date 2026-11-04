// Copyright Dreamrise Studios. All Rights Reserved.

#include "Graph/UMSEDialogueGraphNode.h"

#include "EdGraph/EdGraphPin.h"
#include "Graph/UMSEDialogueEdGraph.h"
#include "Model/UMSEDialogueDocument.h"
#include "ToolMenu.h"
#include "ToolMenuSection.h"

#define LOCTEXT_NAMESPACE "UMSEDialogueGraphNode"

namespace UMSEDialoguePinCategory
{
	const FName Branch(TEXT("UMSEDialogueBranch"));
}

namespace UMSEDialoguePinSubCategory
{
	const FName Input(TEXT("In"));
	const FName Reply(TEXT("Reply"));
	const FName Timeout(TEXT("Timeout"));
	const FName Continue(TEXT("Continue"));
}

namespace UMSEDialoguePinColors
{
	const FLinearColor Reply(0.55f, 0.78f, 0.95f);
	const FLinearColor Timeout(0.92f, 0.28f, 0.26f);
	const FLinearColor Continue(0.36f, 0.85f, 0.45f);
	const FLinearColor Input(0.78f, 0.80f, 0.84f);
}

namespace UMSEDialoguePinNames
{
	const FName Input(TEXT("In"));
	const FName Timeout(TEXT("Timeout"));

	static const TCHAR* ReplyPinPrefix = TEXT("Reply_");

	FName MakeReplyPinName(int32 ReplyIndex)
	{
		return FName(*FString::Printf(TEXT("%s%d"), ReplyPinPrefix, ReplyIndex));
	}

	int32 ParseReplyPinName(FName PinName)
	{
		const FString AsString = PinName.ToString();
		if (!AsString.StartsWith(ReplyPinPrefix, ESearchCase::CaseSensitive))
		{
			return INDEX_NONE;
		}

		const FString IndexPart = AsString.RightChop(FCString::Strlen(ReplyPinPrefix));
		if (IndexPart.IsEmpty() || !IndexPart.IsNumeric())
		{
			return INDEX_NONE;
		}

		return FCString::Atoi(*IndexPart);
	}
}

UUMSEDialogueEdGraph* UUMSEDialogueGraphNode::GetDialogueGraph() const
{
	return Cast<UUMSEDialogueEdGraph>(GetGraph());
}

TSharedPtr<FUMSEDialogueDocument> UUMSEDialogueGraphNode::GetDocument() const
{
	const UUMSEDialogueEdGraph* Graph = GetDialogueGraph();
	return Graph ? Graph->GetDocument() : nullptr;
}

bool UUMSEDialogueGraphNode::IsEntryNode() const
{
	const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument();
	return Document.IsValid() && Document->GetEntryKey() == BranchKey;
}

void UUMSEDialogueGraphNode::AllocateDefaultPins()
{
	// The entry branch is where the dialogue starts, so nothing routes into it.
	if (!IsEntryNode())
	{
		CreatePin(EGPD_Input, UMSEDialoguePinCategory::Branch,
			UMSEDialoguePinSubCategory::Input, UMSEDialoguePinNames::Input);
	}

	const int32 ReplyCount = GetReplyCount();
	for (int32 ReplyIndex = 0; ReplyIndex < ReplyCount; ++ReplyIndex)
	{
		UEdGraphPin* Pin = CreatePin(EGPD_Output, UMSEDialoguePinCategory::Branch,
			UMSEDialoguePinSubCategory::Reply, UMSEDialoguePinNames::MakeReplyPinName(ReplyIndex));

		Pin->PinFriendlyName = GetReplyText(ReplyIndex);
	}

	// The second pin only exists when it can actually lead somewhere. Replies with no
	// timeout need no pin at all - the conversation waits on the player.
	if (!HasFallthroughPin())
	{
		return;
	}

	const bool bContinue = IsContinueBranch();

	// Both cases write ReplyTimeout::NextBranch, so the pin keeps one stable internal
	// name; the sub-category carries the role that drives its colour and label.
	UEdGraphPin* TimeoutPin = CreatePin(EGPD_Output, UMSEDialoguePinCategory::Branch,
		bContinue ? UMSEDialoguePinSubCategory::Continue : UMSEDialoguePinSubCategory::Timeout,
		UMSEDialoguePinNames::Timeout);

	TimeoutPin->PinFriendlyName = bContinue
		? LOCTEXT("ContinuePin", "Continue")
		: LOCTEXT("TimeoutPin", "On Timeout");

	TimeoutPin->PinToolTip = bContinue
		? LOCTEXT("ContinuePinTooltip", "Branch to continue to once this line finishes.").ToString()
		: LOCTEXT("TimeoutPinTooltip", "Branch taken when the reply timeout elapses.").ToString();
}

bool UUMSEDialogueGraphNode::ArePinsOutOfDate() const
{
	int32 ReplyPins = 0;
	const UEdGraphPin* TimeoutPin = nullptr;

	for (const UEdGraphPin* Pin : Pins)
	{
		if (!Pin || Pin->Direction != EGPD_Output)
		{
			continue;
		}

		if (UMSEDialoguePinNames::ParseReplyPinName(Pin->PinName) != INDEX_NONE)
		{
			++ReplyPins;
		}
		else if (Pin->PinName == UMSEDialoguePinNames::Timeout)
		{
			TimeoutPin = Pin;
		}
	}

	if (ReplyPins != GetReplyCount())
	{
		return true;
	}

	// Whether the second pin exists at all, and what it is called, both depend on the
	// Reply Timeout value as well as the reply count - so editing the timeout alone
	// can invalidate the pins.
	const bool bShouldHavePin = HasFallthroughPin();
	if (bShouldHavePin != (TimeoutPin != nullptr))
	{
		return true;
	}

	if (!bShouldHavePin)
	{
		return false;
	}

	const FText Expected = IsContinueBranch()
		? LOCTEXT("ContinuePin", "Continue")
		: LOCTEXT("TimeoutPin", "On Timeout");

	return !TimeoutPin->PinFriendlyName.EqualTo(Expected);
}

bool UUMSEDialogueGraphNode::HasFallthroughPin() const
{
	const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument();
	return Document.IsValid() && Document->HasFallthroughPin(BranchKey);
}

void UUMSEDialogueGraphNode::SynchronizePins()
{
	// Remember connections by pin name so rebuilding does not drop links.
	TMap<FName, TArray<UEdGraphPin*>> PreviousLinks;
	for (UEdGraphPin* Pin : Pins)
	{
		if (Pin && Pin->Direction == EGPD_Output && Pin->LinkedTo.Num() > 0)
		{
			PreviousLinks.Add(Pin->PinName, Pin->LinkedTo);
		}
	}

	TArray<UEdGraphPin*> OldPins = Pins;
	Pins.Reset();

	AllocateDefaultPins();

	for (UEdGraphPin* NewPin : Pins)
	{
		if (!NewPin || NewPin->Direction != EGPD_Output)
		{
			continue;
		}

		if (const TArray<UEdGraphPin*>* Restored = PreviousLinks.Find(NewPin->PinName))
		{
			for (UEdGraphPin* Target : *Restored)
			{
				if (Target)
				{
					NewPin->MakeLinkTo(Target);
				}
			}
		}
	}

	// Detach whatever is left over before discarding it.
	for (UEdGraphPin* OldPin : OldPins)
	{
		if (OldPin)
		{
			OldPin->BreakAllPinLinks();
			OldPin->MarkAsGarbage();
		}
	}
}

FText UUMSEDialogueGraphNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	const FText Speaker = GetSpeakerName();
	if (!Speaker.IsEmpty())
	{
		return Speaker;
	}

	const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument();
	if (Document.IsValid())
	{
		const FName UID = Document->GetBranchUID(BranchKey);
		if (!UID.IsNone())
		{
			return FText::FromName(UID);
		}
	}

	return FText::Format(LOCTEXT("UnnamedBranch", "Branch {0}"), BranchKey.ToText());
}

FText UUMSEDialogueGraphNode::GetTooltipText() const
{
	const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument();
	if (!Document.IsValid())
	{
		return FText::GetEmpty();
	}

	const FText Base = FText::Format(
		LOCTEXT("NodeTooltip", "Branch UID: {0}\nReplies: {1}"),
		FText::FromName(Document->GetBranchUID(BranchKey)),
		FText::AsNumber(GetReplyCount()));

	// The node badge only says Error / Warning / Note, so the detail belongs here.
	if (bHasCompilerMessage && !ErrorMsg.IsEmpty())
	{
		return FText::Format(
			LOCTEXT("NodeTooltipWithIssues", "{0}\n\n{1}"),
			Base, FText::FromString(ErrorMsg));
	}

	return Base;
}

FLinearColor UUMSEDialogueGraphNode::GetNodeTitleColor() const
{
	// Entry branch is called out so the conversation's start is obvious at a glance.
	return IsEntryNode()
		? FLinearColor(0.16f, 0.44f, 0.22f)
		: FLinearColor(0.12f, 0.20f, 0.36f);
}

bool UUMSEDialogueGraphNode::CanUserDeleteNode() const
{
	// The entry branch is the dialogue's start; deleting it would leave the runtime
	// with nowhere to begin.
	return !IsEntryNode();
}

bool UUMSEDialogueGraphNode::CanDuplicateNode() const
{
	return true;
}

void UUMSEDialogueGraphNode::GetNodeContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const
{
	if (!Menu || !Context || Context->Pin != nullptr)
	{
		return;
	}

	FToolMenuSection& Section = Menu->AddSection(
		TEXT("UMSEDialogueNodeActions"),
		LOCTEXT("NodeActionsHeader", "Dialogue Branch"));

	UUMSEDialogueGraphNode* MutableThis = const_cast<UUMSEDialogueGraphNode*>(this);

	Section.AddMenuEntry(
		TEXT("AddReply"),
		LOCTEXT("AddReply", "Add Reply"),
		LOCTEXT("AddReplyTooltip", "Append a new player reply to this branch."),
		FSlateIcon(),
		FUIAction(FExecuteAction::CreateLambda([MutableThis]()
		{
			if (const TSharedPtr<FUMSEDialogueDocument> Document = MutableThis->GetDocument())
			{
				Document->AddReply(MutableThis->BranchKey);
			}
		})));
}

// ---------------------------------------------------------------------------
// Display helpers
// ---------------------------------------------------------------------------

FText UUMSEDialogueGraphNode::GetSpeakerName() const
{
	const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument();
	return Document.IsValid() ? Document->GetSpeakerName(BranchKey) : FText::GetEmpty();
}

FText UUMSEDialogueGraphNode::GetSpokenTextPreview() const
{
	const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument();
	return Document.IsValid() ? Document->GetPreviewSpokenText(BranchKey) : FText::GetEmpty();
}

FText UUMSEDialogueGraphNode::GetBranchKeyLabel() const
{
	return BranchKey.ToText();
}

int32 UUMSEDialogueGraphNode::GetReplyCount() const
{
	const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument();
	return Document.IsValid() ? Document->GetReplyCount(BranchKey) : 0;
}

FText UUMSEDialogueGraphNode::GetReplyText(int32 ReplyIndex) const
{
	const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument();
	if (!Document.IsValid())
	{
		return FText::GetEmpty();
	}

	const FText Text = Document->GetReplyText(BranchKey, ReplyIndex);
	return Text.IsEmpty()
		? FText::Format(LOCTEXT("UnnamedReply", "Reply {0}"), FText::AsNumber(ReplyIndex))
		: Text;
}

bool UUMSEDialogueGraphNode::HasTimeout() const
{
	const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument();
	return Document.IsValid() && Document->HasTimeout(BranchKey);
}

bool UUMSEDialogueGraphNode::IsContinueBranch() const
{
	const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument();
	return Document.IsValid() && Document->IsContinueBranch(BranchKey);
}


// ---------------------------------------------------------------------------
// Position
// ---------------------------------------------------------------------------

void UUMSEDialogueGraphNode::PushPositionToDocument() const
{
	if (const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument())
	{
		Document->SetGraphPosition(BranchKey, FVector2D(NodePosX, NodePosY));
	}
}

void UUMSEDialogueGraphNode::PullPositionFromDocument()
{
	if (const TSharedPtr<FUMSEDialogueDocument> Document = GetDocument())
	{
		const FVector2D Position = Document->GetGraphPosition(BranchKey);
		NodePosX = FMath::RoundToInt(Position.X);
		NodePosY = FMath::RoundToInt(Position.Y);
	}
}

#undef LOCTEXT_NAMESPACE
