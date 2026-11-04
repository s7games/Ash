// Copyright Dreamrise Studios. All Rights Reserved.

#include "Slate/SUMSEDialogueGraphNode.h"

#include "Containers/Ticker.h"
#include "Graph/UMSEDialogueGraphNode.h"
#include "Model/UMSEDialogueDocument.h"
#include "Logging/TokenizedMessage.h"
#include "SGraphPin.h"
#include "SNodePanel.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SUMSEDialogueGraphNode"

namespace UMSEDialogueNodeLayout
{
	/** Keeps long lines readable without letting a node grow without bound. */
	static constexpr float PreviewWrapWidth = 260.0f;
	static constexpr float MinTitleWidth = 180.0f;
}

void SUMSEDialogueGraphNode::Construct(const FArguments& InArgs, UUMSEDialogueGraphNode* InNode)
{
	GraphNode = InNode;
	SetCursor(EMouseCursor::CardinalCross);
	UpdateGraphNode();
}

UUMSEDialogueGraphNode* SUMSEDialogueGraphNode::GetDialogueNode() const
{
	return Cast<UUMSEDialogueGraphNode>(GraphNode);
}

FText SUMSEDialogueGraphNode::GetSpeakerName() const
{
	const UUMSEDialogueGraphNode* Node = GetDialogueNode();
	return Node ? Node->GetNodeTitle(ENodeTitleType::ListView) : FText::GetEmpty();
}

FText SUMSEDialogueGraphNode::GetBranchKeyLabel() const
{
	const UUMSEDialogueGraphNode* Node = GetDialogueNode();
	return Node ? Node->GetBranchKeyLabel() : FText::GetEmpty();
}

FText SUMSEDialogueGraphNode::GetSpokenTextPreview() const
{
	const UUMSEDialogueGraphNode* Node = GetDialogueNode();
	return Node ? Node->GetSpokenTextPreview() : FText::GetEmpty();
}

EVisibility SUMSEDialogueGraphNode::GetStartIconVisibility() const
{
	const UUMSEDialogueGraphNode* Node = GetDialogueNode();
	return (Node && Node->IsEntryNode()) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SUMSEDialogueGraphNode::GetPreviewVisibility() const
{
	return GetSpokenTextPreview().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
}

FSlateColor SUMSEDialogueGraphNode::GetTitleBackgroundColor() const
{
	const UUMSEDialogueGraphNode* Node = GetDialogueNode();
	return Node ? FSlateColor(Node->GetNodeTitleColor()) : FSlateColor(FLinearColor::Gray);
}

void SUMSEDialogueGraphNode::UpdateGraphNode()
{
	InputPins.Empty();
	OutputPins.Empty();

	RightNodeBox.Reset();
	LeftNodeBox.Reset();

	// SNodePanel::SNode::ContentScale is deliberately not bound here. Epic's own
	// SGraphNode binds it, which is where this node's boilerplate came from, but
	// nothing in the graph editor has ever read the attribute - not on 5.4, and 5.8
	// marks it deprecated with "the attribute was unused and can be removed", warning
	// that binding it stops compiling in the next release.

	// Creates the coloured message box the engine draws above a node.
	SetupErrorReporting();

	GetOrAddSlot(ENodeZone::Center)
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Center)
	[
		SNew(SVerticalBox)

		// --- Validation message ---------------------------------------------
		+ SVerticalBox::Slot()
		.AutoHeight()
		.HAlign(HAlign_Fill)
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 2.0f))
		[
			ErrorReporting->AsWidget()
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Graph.Node.Body"))
			.Padding(0.0f)
			[
				SNew(SVerticalBox)

				// --- Title bar ---------------------------------------------
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("Graph.Node.ColorSpill"))
				.BorderBackgroundColor(this, &SUMSEDialogueGraphNode::GetTitleBackgroundColor)
				.Padding(FMargin(10.0f, 6.0f))
				[
					SNew(SBox)
					.MinDesiredWidth(UMSEDialogueNodeLayout::MinTitleWidth)
					[
						SNew(SHorizontalBox)

						// Start marker, so the dialogue's entry point is unmistakable.
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.0f, 0.0f, 6.0f, 0.0f)
						[
							SNew(SImage)
							.Image(FAppStyle::GetBrush("Icons.Play"))
							.ColorAndOpacity(FLinearColor(0.75f, 1.0f, 0.80f))
							.ToolTipText(LOCTEXT("StartNodeTooltip", "The dialogue starts here."))
							.Visibility(this, &SUMSEDialogueGraphNode::GetStartIconVisibility)
						]

						// Branch indices are an implementation detail: the designer
						// authors flow by connecting pins, never by referencing a
						// number, so no index is shown anywhere on the node.
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(this, &SUMSEDialogueGraphNode::GetSpeakerName)
							.TextStyle(FAppStyle::Get(), "Graph.Node.NodeTitle")
							.ColorAndOpacity(FLinearColor::White)
						]
					]
				]
			]

			// --- Spoken text preview ---------------------------------------
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(10.0f, 6.0f, 10.0f, 2.0f))
			[
				SNew(SBox)
				.MaxDesiredWidth(UMSEDialogueNodeLayout::PreviewWrapWidth)
				.Visibility(this, &SUMSEDialogueGraphNode::GetPreviewVisibility)
				[
					SNew(STextBlock)
					.Text(this, &SUMSEDialogueGraphNode::GetSpokenTextPreview)
					.AutoWrapText(true)
					.ColorAndOpacity(FLinearColor(0.82f, 0.82f, 0.82f))
				]
			]

			// --- Pins -------------------------------------------------------
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 4.0f, 0.0f, 6.0f))
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Top)
				.Padding(4.0f, 0.0f)
				[
					SAssignNew(LeftNodeBox, SVerticalBox)
				]

				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNew(SSpacer)
					.Size(FVector2D(16.0f, 1.0f))
				]

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Top)
				.Padding(4.0f, 0.0f)
				[
					SAssignNew(RightNodeBox, SVerticalBox)
				]
			]

			// --- Add answer -------------------------------------------------
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			.Padding(FMargin(0.0f, 0.0f, 8.0f, 6.0f))
			[
				SNew(SButton)
				.ButtonStyle(FAppStyle::Get(), "SimpleButton")
				.ToolTipText(LOCTEXT("AddAnswerTooltip", "Add a player reply to this branch."))
				.OnClicked(this, &SUMSEDialogueGraphNode::OnAddAnswerClicked)
				.ContentPadding(FMargin(4.0f, 1.0f))
				[
					SNew(SHorizontalBox)

					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SImage)
						.Image(FAppStyle::GetBrush("Icons.Plus"))
						.ColorAndOpacity(FLinearColor(0.7f, 0.7f, 0.7f))
					]

					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(4.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("AddAnswer", "Add Answer"))
						.ColorAndOpacity(FLinearColor(0.7f, 0.7f, 0.7f))
					]
				]
			]
		]
	]
	];

	CreatePinWidgets();
}

void SUMSEDialogueGraphNode::UpdateErrorInfo()
{
	SGraphNode::UpdateErrorInfo();

	// A short badge keeps the node compact; the detail lives in the node tooltip and
	// in the Validation panel, which highlights this branch when the node is selected.
	if (GraphNode && GraphNode->bHasCompilerMessage)
	{
		if (GraphNode->ErrorType <= EMessageSeverity::Error)
		{
			ErrorMsg = TEXT("Error");
		}
		else if (GraphNode->ErrorType <= EMessageSeverity::Warning)
		{
			ErrorMsg = TEXT("Warning");
		}
		else
		{
			ErrorMsg = TEXT("Note");
		}
	}
}

void SUMSEDialogueGraphNode::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SGraphNode::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// Validation runs outside the widget, so poll for a changed message rather than
	// rebuilding the node. This is a cheap comparison that only does work when the
	// message actually differs.
	if (!GraphNode || !ErrorReporting.IsValid())
	{
		return;
	}

	const bool bHasMessage = GraphNode->bHasCompilerMessage != 0;
	if (bHasMessage == bCachedHasMessage && GraphNode->ErrorMsg == CachedNodeMessage)
	{
		return;
	}

	bCachedHasMessage = bHasMessage;
	CachedNodeMessage = GraphNode->ErrorMsg;

	UpdateErrorInfo();
	ErrorReporting->SetError(ErrorMsg);
}

FReply SUMSEDialogueGraphNode::OnAddAnswerClicked()
{
	UUMSEDialogueGraphNode* Node = GetDialogueNode();
	if (!Node)
	{
		return FReply::Handled();
	}

	// Adding a reply rebuilds the graph, which destroys this very widget. Defer to
	// the next tick so the click finishes unwinding first.
	TWeakObjectPtr<UUMSEDialogueGraphNode> WeakNode(Node);

	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[WeakNode](float) -> bool
		{
			if (UUMSEDialogueGraphNode* PinnedNode = WeakNode.Get())
			{
				if (const TSharedPtr<FUMSEDialogueDocument> Document = PinnedNode->GetDocument())
				{
					const FScopedTransaction Transaction(
						NSLOCTEXT("SUMSEDialogueGraphNode", "AddAnswerTransaction", "Add Answer"));
					Document->AddReply(PinnedNode->BranchKey);
				}
			}
			return false; // one-shot
		}), 0.0f);

	return FReply::Handled();
}

void SUMSEDialogueGraphNode::CreatePinWidgets()
{
	const UUMSEDialogueGraphNode* Node = GetDialogueNode();
	if (!Node)
	{
		return;
	}

	for (UEdGraphPin* Pin : Node->Pins)
	{
		if (!Pin || Pin->bHidden)
		{
			continue;
		}

		AddPin(SNew(SGraphPin, Pin));
	}
}

void SUMSEDialogueGraphNode::AddPin(const TSharedRef<SGraphPin>& PinToAdd)
{
	PinToAdd->SetOwner(SharedThis(this));

	const UEdGraphPin* PinObject = PinToAdd->GetPinObj();
	const bool bIsInput = PinObject && PinObject->Direction == EGPD_Input;

	const TSharedPtr<SVerticalBox> TargetBox = bIsInput ? LeftNodeBox : RightNodeBox;
	if (!TargetBox.IsValid())
	{
		return;
	}

	TargetBox->AddSlot()
	.AutoHeight()
	.HAlign(bIsInput ? HAlign_Left : HAlign_Right)
	.VAlign(VAlign_Center)
	.Padding(0.0f, 2.0f)
	[
		PinToAdd
	];

	if (bIsInput)
	{
		InputPins.Add(PinToAdd);
	}
	else
	{
		OutputPins.Add(PinToAdd);
	}
}

#undef LOCTEXT_NAMESPACE
