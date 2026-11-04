// Copyright Dreamrise Studios. All Rights Reserved.

#include "Graph/UMSEDialogueGraphSchema.h"

#include "Graph/UMSEDialogueConnectionDrawingPolicy.h"
#include "Graph/UMSEDialogueEdGraph.h"
#include "Graph/UMSEDialogueGraphNode.h"
#include "Model/UMSEDialogueDocument.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "UMSEDialogueEditorSettings.h"
#include "ToolMenu.h"
#include "ToolMenuSection.h"

#define LOCTEXT_NAMESPACE "UMSEDialogueGraphSchema"

// ---------------------------------------------------------------------------
// New branch action
// ---------------------------------------------------------------------------

UEdGraphNode* FUMSEDialogueSchemaAction_NewBranch::PerformAction(
	UEdGraph* ParentGraph, UEdGraphPin* FromPin, UMSE_GRAPH_LOCATION_ARG Location, bool bSelectNewNode)
{
	UUMSEDialogueEdGraph* Graph = Cast<UUMSEDialogueEdGraph>(ParentGraph);
	if (!Graph)
	{
		return nullptr;
	}

	const TSharedPtr<FUMSEDialogueDocument> Document = Graph->GetDocument();
	if (!Document.IsValid())
	{
		return nullptr;
	}

	const FScopedTransaction Transaction(LOCTEXT("AddBranchTransaction", "Add Dialogue Branch"));

	const FVector2D SpawnLocation = UMSE_GRAPH_LOCATION_TO_VECTOR2D(Location);

	const TArray<FUMSEDialogueBranchPreset>& Presets = UUMSEDialogueEditorSettings::Get().BranchPresets;

	const FUMSEBranchKey NewKey = Presets.IsValidIndex(PresetIndex)
		? Document->AddBranchFromPreset(SpawnLocation, Presets[PresetIndex])
		: Document->AddBranch(SpawnLocation);

	// AddBranch broadcasts a structure change, which the toolkit turns into a graph
	// rebuild, so the node we want already exists by the time we get here.
	UUMSEDialogueGraphNode* NewNode = Graph->FindNodeForBranch(NewKey);
	if (!NewNode)
	{
		return nullptr;
	}

	// Wire up the drag that started this, if any.
	if (FromPin && FromPin->Direction == EGPD_Output)
	{
		if (UEdGraphPin* InputPin = NewNode->FindPin(UMSEDialoguePinNames::Input, EGPD_Input))
		{
			Graph->GetSchema()->TryCreateConnection(FromPin, InputPin);
		}
	}

	if (bSelectNewNode)
	{
		TSet<const UEdGraphNode*> NewSelection;
		NewSelection.Add(NewNode);
		Graph->SelectNodeSet(NewSelection, /*bFromUI*/ true);
	}

	return NewNode;
}

// ---------------------------------------------------------------------------
// Document synchronisation
// ---------------------------------------------------------------------------

void UUMSEDialogueGraphSchema::SyncOutputPinToDocument(UEdGraphPin* Pin)
{
	if (!Pin || Pin->Direction != EGPD_Output)
	{
		return;
	}

	UUMSEDialogueGraphNode* SourceNode = Cast<UUMSEDialogueGraphNode>(Pin->GetOwningNodeUnchecked());
	if (!SourceNode)
	{
		return;
	}

	UUMSEDialogueEdGraph* Graph = SourceNode->GetDialogueGraph();
	if (!Graph || Graph->IsRebuilding())
	{
		// The graph is mirroring the document, not the other way round.
		return;
	}

	const TSharedPtr<FUMSEDialogueDocument> Document = Graph->GetDocument();
	if (!Document.IsValid())
	{
		return;
	}

	// Resolve what this pin now points at. Output pins carry at most one link.
	const UUMSEDialogueGraphNode* TargetNode = nullptr;
	for (const UEdGraphPin* Linked : Pin->LinkedTo)
	{
		if (Linked)
		{
			TargetNode = Cast<UUMSEDialogueGraphNode>(Linked->GetOwningNodeUnchecked());
			if (TargetNode)
			{
				break;
			}
		}
	}

	const int32 ReplyIndex = UMSEDialoguePinNames::ParseReplyPinName(Pin->PinName);

	if (ReplyIndex != INDEX_NONE)
	{
		if (TargetNode)
		{
			Document->SetReplyTarget(SourceNode->BranchKey, ReplyIndex, TargetNode->BranchKey);
		}
		else
		{
			Document->ClearReplyTarget(SourceNode->BranchKey, ReplyIndex);
		}
		return;
	}

	if (Pin->PinName == UMSEDialoguePinNames::Timeout)
	{
		if (TargetNode)
		{
			Document->SetTimeoutTarget(SourceNode->BranchKey, TargetNode->BranchKey);
		}
		else
		{
			Document->ClearTimeoutTarget(SourceNode->BranchKey);
		}
	}
}

// ---------------------------------------------------------------------------
// UEdGraphSchema
// ---------------------------------------------------------------------------

void UUMSEDialogueGraphSchema::GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const
{
	// Presets first: they are what designers reach for most, and each arrives with its
	// speaker tag and a placeholder line already filled in.
	const TArray<FUMSEDialogueBranchPreset>& Presets = UUMSEDialogueEditorSettings::Get().BranchPresets;

	for (int32 PresetIndex = 0; PresetIndex < Presets.Num(); ++PresetIndex)
	{
		const FUMSEDialogueBranchPreset& Preset = Presets[PresetIndex];
		if (Preset.Label.IsEmpty())
		{
			continue;
		}

		TSharedPtr<FUMSEDialogueSchemaAction_NewBranch> PresetAction =
			MakeShared<FUMSEDialogueSchemaAction_NewBranch>(
				FText::GetEmpty(),
				FText::Format(LOCTEXT("AddPresetBranchAction", "Add {0}"), FText::FromString(Preset.Label)),
				FText::Format(
					LOCTEXT("AddPresetBranchActionTooltip", "Create a branch spoken by {0}, pre-filled with a placeholder line."),
					FText::FromName(Preset.SpeakerUIDTag)),
				/*Grouping*/ 1);

		PresetAction->PresetIndex = PresetIndex;
		ContextMenuBuilder.AddAction(PresetAction);
	}

	TSharedPtr<FUMSEDialogueSchemaAction_NewBranch> NewBranchAction = MakeShared<FUMSEDialogueSchemaAction_NewBranch>(
		FText::GetEmpty(),
		LOCTEXT("AddBranchAction", "Add Empty Dialogue Branch"),
		LOCTEXT("AddBranchActionTooltip", "Create a new branch with nothing filled in."),
		/*Grouping*/ 0);

	ContextMenuBuilder.AddAction(NewBranchAction);
}

const FPinConnectionResponse UUMSEDialogueGraphSchema::CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const
{
	if (!A || !B)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("InvalidPin", "Invalid pin."));
	}

	if (A == B)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("SamePin", "Cannot connect a pin to itself."));
	}

	if (A->Direction == B->Direction)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW,
			LOCTEXT("SameDirection", "Connect a reply output to a branch input."));
	}

	if (A->PinType.PinCategory != UMSEDialoguePinCategory::Branch
		|| B->PinType.PinCategory != UMSEDialoguePinCategory::Branch)
	{
		return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, LOCTEXT("WrongCategory", "Incompatible pin types."));
	}

	// A reply leads to exactly one branch, so a second link replaces the first.
	//
	// Self-connections are allowed to be drawn but do not make a branch reachable -
	// nothing else leads there, so the conversation never arrives. Validation reports
	// that as an error rather than the schema refusing the wire, so the designer can
	// build a loop as an intermediate step and see exactly what is wrong with it.
	const bool bAIsOutput = (A->Direction == EGPD_Output);
	const UEdGraphPin* OutputPin = bAIsOutput ? A : B;

	if (OutputPin->LinkedTo.Num() > 0)
	{
		return FPinConnectionResponse(
			bAIsOutput ? CONNECT_RESPONSE_BREAK_OTHERS_A : CONNECT_RESPONSE_BREAK_OTHERS_B,
			LOCTEXT("ReplaceLink", "Replace existing link"));
	}

	return FPinConnectionResponse(CONNECT_RESPONSE_MAKE, LOCTEXT("Connect", "Connect branches"));
}

bool UUMSEDialogueGraphSchema::TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const
{
	const bool bModified = Super::TryCreateConnection(A, B);

	if (bModified)
	{
		// Whichever side was the output now owns the stored link.
		SyncOutputPinToDocument(A && A->Direction == EGPD_Output ? A : B);
	}

	return bModified;
}

void UUMSEDialogueGraphSchema::BreakPinLinks(UEdGraphPin& TargetPin, bool bSendsNodeNotifcation) const
{
	// Capture the pins on the far side before the links are severed, so outputs that
	// were pointing at this input can be cleared too.
	TArray<UEdGraphPin*> AffectedOutputs;
	if (TargetPin.Direction == EGPD_Input)
	{
		AffectedOutputs.Append(TargetPin.LinkedTo);
	}

	Super::BreakPinLinks(TargetPin, bSendsNodeNotifcation);

	if (TargetPin.Direction == EGPD_Output)
	{
		SyncOutputPinToDocument(&TargetPin);
	}
	else
	{
		for (UEdGraphPin* Output : AffectedOutputs)
		{
			SyncOutputPinToDocument(Output);
		}
	}
}

void UUMSEDialogueGraphSchema::BreakSinglePinLink(UEdGraphPin* SourcePin, UEdGraphPin* TargetPin) const
{
	Super::BreakSinglePinLink(SourcePin, TargetPin);

	SyncOutputPinToDocument(SourcePin && SourcePin->Direction == EGPD_Output ? SourcePin : TargetPin);
}

void UUMSEDialogueGraphSchema::BreakNodeLinks(UEdGraphNode& TargetNode) const
{
	// Outputs elsewhere that point at this node must be cleared as well.
	TArray<UEdGraphPin*> AffectedOutputs;
	for (UEdGraphPin* Pin : TargetNode.Pins)
	{
		if (!Pin)
		{
			continue;
		}

		if (Pin->Direction == EGPD_Input)
		{
			AffectedOutputs.Append(Pin->LinkedTo);
		}
		else
		{
			AffectedOutputs.Add(Pin);
		}
	}

	Super::BreakNodeLinks(TargetNode);

	for (UEdGraphPin* Output : AffectedOutputs)
	{
		SyncOutputPinToDocument(Output);
	}
}

FLinearColor UUMSEDialogueGraphSchema::GetPinTypeColor(const FEdGraphPinType& PinType) const
{
	// Colour by role so the three kinds of outgoing link are distinguishable at a
	// glance, without having to read the pin labels.
	if (PinType.PinSubCategory == UMSEDialoguePinSubCategory::Timeout)
	{
		return UMSEDialoguePinColors::Timeout;
	}
	if (PinType.PinSubCategory == UMSEDialoguePinSubCategory::Continue)
	{
		return UMSEDialoguePinColors::Continue;
	}
	if (PinType.PinSubCategory == UMSEDialoguePinSubCategory::Input)
	{
		return UMSEDialoguePinColors::Input;
	}

	return UMSEDialoguePinColors::Reply;
}

FConnectionDrawingPolicy* UUMSEDialogueGraphSchema::CreateConnectionDrawingPolicy(
	int32 InBackLayerID,
	int32 InFrontLayerID,
	float InZoomFactor,
	const FSlateRect& InClippingRect,
	FSlateWindowElementList& InDrawElements,
	UEdGraph* InGraphObj) const
{
	return new FUMSEDialogueConnectionDrawingPolicy(
		InBackLayerID, InFrontLayerID, InZoomFactor, InClippingRect, InDrawElements, InGraphObj);
}

void UUMSEDialogueGraphSchema::GetContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const
{
	Super::GetContextMenuActions(Menu, Context);

	if (!Menu || !Context)
	{
		return;
	}

	if (!Context->Pin || Context->Pin->Direction != EGPD_Output)
	{
		return;
	}

	UEdGraphPin* Pin = const_cast<UEdGraphPin*>(Context->Pin);
	const UUMSEDialogueGraphSchema* Schema = this;

	FToolMenuSection& Section = Menu->AddSection(
		TEXT("UMSEDialoguePinActions"),
		LOCTEXT("PinActionsHeader", "Dialogue"));

	if (Pin->LinkedTo.Num() > 0)
	{
		Section.AddMenuEntry(
			TEXT("BreakDialogueLink"),
			LOCTEXT("BreakLink", "Break Link"),
			LOCTEXT("BreakLinkTooltip", "Clear this branch target."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([Pin, Schema]()
			{
				const FScopedTransaction Transaction(LOCTEXT("BreakLinkTransaction", "Break Dialogue Link"));
				Schema->BreakPinLinks(*Pin, /*bSendsNodeNotifcation*/ true);
			})));
	}

	// Reply pins can be removed outright; the Continue / On Timeout pin cannot.
	const int32 ReplyIndex = UMSEDialoguePinNames::ParseReplyPinName(Pin->PinName);
	if (ReplyIndex == INDEX_NONE)
	{
		return;
	}

	UUMSEDialogueGraphNode* OwningNode = Cast<UUMSEDialogueGraphNode>(Pin->GetOwningNodeUnchecked());
	if (!OwningNode)
	{
		return;
	}

	Section.AddMenuEntry(
		TEXT("RemoveDialogueAnswer"),
		LOCTEXT("RemoveAnswer", "Remove Answer"),
		LOCTEXT("RemoveAnswerTooltip", "Delete this player reply from the branch."),
		FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Delete"),
		FUIAction(FExecuteAction::CreateLambda([OwningNode, ReplyIndex]()
		{
			if (const TSharedPtr<FUMSEDialogueDocument> Document = OwningNode->GetDocument())
			{
				const FScopedTransaction Transaction(LOCTEXT("RemoveAnswerTransaction", "Remove Answer"));
				Document->RemoveReply(OwningNode->BranchKey, ReplyIndex);
			}
		})));
}

#undef LOCTEXT_NAMESPACE
