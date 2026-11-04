// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ConnectionDrawingPolicy.h"

class UEdGraph;

/**
 * Draws the wires between dialogue branches.
 *
 * A custom schema MUST supply one of these. SGraphPanel resolves its drawing policy
 * from the schema first, then from registered pin-connection factories, then from a
 * hardcoded list of engine schemas (K2, Material, AnimGraph, ...). A schema that
 * matches none of those gets a null policy and its connections are simply never
 * rendered - nodes and pins appear, but no wires do.
 */
class UMSEDIALOGUEEDITOR_API FUMSEDialogueConnectionDrawingPolicy : public FConnectionDrawingPolicy
{
public:
	FUMSEDialogueConnectionDrawingPolicy(
		int32 InBackLayerID,
		int32 InFrontLayerID,
		float InZoomFactor,
		const FSlateRect& InClippingRect,
		FSlateWindowElementList& InDrawElements,
		UEdGraph* InGraphObj);

	//~ Begin FConnectionDrawingPolicy
	virtual void DetermineWiringStyle(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, FConnectionParams& Params) override;
	//~ End FConnectionDrawingPolicy

private:
	UEdGraph* GraphObj = nullptr;
};
