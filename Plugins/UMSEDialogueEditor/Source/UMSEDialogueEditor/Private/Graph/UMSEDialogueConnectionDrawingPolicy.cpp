// Copyright Dreamrise Studios. All Rights Reserved.

#include "Graph/UMSEDialogueConnectionDrawingPolicy.h"

#include "Graph/UMSEDialogueGraphNode.h"

namespace UMSEDialogueWireStyle
{
	// Wire colours come from the shared pin palette, so a wire always matches the pin
	// it leaves from.
	static constexpr float NormalThickness = 1.6f;
	static constexpr float SelectedThickness = 3.0f;
}

FUMSEDialogueConnectionDrawingPolicy::FUMSEDialogueConnectionDrawingPolicy(
	int32 InBackLayerID,
	int32 InFrontLayerID,
	float InZoomFactor,
	const FSlateRect& InClippingRect,
	FSlateWindowElementList& InDrawElements,
	UEdGraph* InGraphObj)
	: FConnectionDrawingPolicy(InBackLayerID, InFrontLayerID, InZoomFactor, InClippingRect, InDrawElements)
	, GraphObj(InGraphObj)
{
}

void FUMSEDialogueConnectionDrawingPolicy::DetermineWiringStyle(
	UEdGraphPin* OutputPin, UEdGraphPin* InputPin, FConnectionParams& Params)
{
	Params.AssociatedPin1 = OutputPin;
	Params.AssociatedPin2 = InputPin;

	// The pin's sub-category already records its role, so the wire simply inherits the
	// colour of the pin it leaves from.
	const FName Role = OutputPin ? OutputPin->PinType.PinSubCategory : NAME_None;
	const bool bIsTimeout = (Role == UMSEDialoguePinSubCategory::Timeout);

	if (bIsTimeout)
	{
		Params.WireColor = UMSEDialoguePinColors::Timeout;
	}
	else if (Role == UMSEDialoguePinSubCategory::Continue)
	{
		Params.WireColor = UMSEDialoguePinColors::Continue;
	}
	else
	{
		Params.WireColor = UMSEDialoguePinColors::Reply;
	}

	Params.WireThickness = UMSEDialogueWireStyle::NormalThickness;

	const bool bEmphasise = HoveredPins.Num() > 0
		&& ((OutputPin && HoveredPins.Contains(OutputPin)) || (InputPin && HoveredPins.Contains(InputPin)));

	if (bEmphasise)
	{
		Params.WireThickness = UMSEDialogueWireStyle::SelectedThickness;
		Params.bDrawBubbles = true;
	}
	else if (bIsTimeout)
	{
		// Bubbles only on a genuine timeout, so a timed auto-advance reads
		// differently from a plain continue.
		Params.bDrawBubbles = true;
	}
}
