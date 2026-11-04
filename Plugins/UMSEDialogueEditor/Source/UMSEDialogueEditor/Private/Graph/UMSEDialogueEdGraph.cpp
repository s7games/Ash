// Copyright Dreamrise Studios. All Rights Reserved.

#include "Graph/UMSEDialogueEdGraph.h"

// FEdGraphEditAction and the GRAPHACTION_* flags are defined here; EdGraph.h and
// BlueprintUtilities.h only forward-declare the struct.
#include "GraphEditAction.h"
#include "Graph/UMSEDialogueGraphNode.h"
#include "Graph/UMSEDialogueGraphSchema.h"
#include "Model/UMSEDialogueDocument.h"

FUMSEDialogueGraphRebuildScope::FUMSEDialogueGraphRebuildScope(UUMSEDialogueEdGraph* InGraph)
	: Graph(InGraph)
	, bPrevious(InGraph && InGraph->IsRebuilding())
{
	if (Graph)
	{
		Graph->SetRebuilding(true);
	}
}

FUMSEDialogueGraphRebuildScope::~FUMSEDialogueGraphRebuildScope()
{
	if (Graph)
	{
		Graph->SetRebuilding(bPrevious);
	}
}

void UUMSEDialogueEdGraph::SetDocument(const TSharedPtr<FUMSEDialogueDocument>& InDocument)
{
	Document = InDocument;
	Schema = UUMSEDialogueGraphSchema::StaticClass();
}

UUMSEDialogueGraphNode* UUMSEDialogueEdGraph::FindNodeForBranch(const FUMSEBranchKey& Key) const
{
	for (UEdGraphNode* Node : Nodes)
	{
		UUMSEDialogueGraphNode* DialogueNode = Cast<UUMSEDialogueGraphNode>(Node);
		if (DialogueNode && DialogueNode->BranchKey == Key)
		{
			return DialogueNode;
		}
	}

	return nullptr;
}

void UUMSEDialogueEdGraph::RebuildFromDocument()
{
	FUMSEDialogueGraphRebuildScope RebuildGuard(this);

	Modify();

	// Drop the old representation entirely; the document is the source of truth.
	for (int32 Index = Nodes.Num() - 1; Index >= 0; --Index)
	{
		if (UEdGraphNode* Node = Nodes[Index])
		{
			Node->BreakAllNodeLinks();
			Node->DestroyNode();
		}
	}
	Nodes.Reset();

	if (!Document.IsValid())
	{
		NotifyGraphChanged();
		return;
	}

	const TArray<FUMSEBranchKey>& Keys = Document->GetOrderedKeys();
	Nodes.Reserve(Keys.Num());

	for (const FUMSEBranchKey& Key : Keys)
	{
		UUMSEDialogueGraphNode* Node = NewObject<UUMSEDialogueGraphNode>(this, UUMSEDialogueGraphNode::StaticClass(), NAME_None, RF_Transactional);
		Node->BranchKey = Key;
		Node->CreateNewGuid();
		Node->AllocateDefaultPins();
		Node->PullPositionFromDocument();

		AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
	}

	RefreshLinks();

	NotifyGraphChanged();
}

UUMSEDialogueGraphNode* UUMSEDialogueEdGraph::CreateNodeForBranch(const FUMSEBranchKey& Key, bool bSelectNewNode)
{
	if (!Document.IsValid())
	{
		return nullptr;
	}

	UUMSEDialogueGraphNode* Node = nullptr;

	{
		FUMSEDialogueGraphRebuildScope RebuildGuard(this);

		Node = NewObject<UUMSEDialogueGraphNode>(this, UUMSEDialogueGraphNode::StaticClass(), NAME_None, RF_Transactional);
		Node->BranchKey = Key;
		Node->CreateNewGuid();
		Node->AllocateDefaultPins();
		Node->PullPositionFromDocument();

		Modify();
		Nodes.Add(Node);
		Node->SetFlags(RF_Transactional);
	}

	// A targeted add lets SGraphPanel create just this one widget. A bare
	// NotifyGraphChanged would be a GRAPHACTION_Default and rebuild everything.
	FEdGraphEditAction AddAction;
	AddAction.Action = GRAPHACTION_AddNode;
	AddAction.Graph = this;
	AddAction.Nodes.Add(Node);
	AddAction.bUserInvoked = bSelectNewNode;
	NotifyGraphChanged(AddAction);

	return Node;
}

void UUMSEDialogueEdGraph::RemoveNodeForBranch(const FUMSEBranchKey& RemovedKey)
{
	FUMSEDialogueGraphRebuildScope RebuildGuard(this);

	if (UUMSEDialogueGraphNode* Doomed = FindNodeForBranch(RemovedKey))
	{
		Doomed->BreakAllNodeLinks();
		RemoveNode(Doomed);
	}

	// Keys are positional, so every branch after the removed one moved down.
	for (UEdGraphNode* Node : Nodes)
	{
		if (UUMSEDialogueGraphNode* DialogueNode = Cast<UUMSEDialogueGraphNode>(Node))
		{
			if (DialogueNode->BranchKey.Index > RemovedKey.Index)
			{
				--DialogueNode->BranchKey.Index;
			}
		}
	}
}

void UUMSEDialogueEdGraph::RefreshLinks()
{
	if (!Document.IsValid())
	{
		return;
	}

	FUMSEDialogueGraphRebuildScope RebuildGuard(this);

	// Rebuild every link from stored branch targets. Cheaper and far less error-prone
	// than trying to diff against what the graph currently shows.
	for (UEdGraphNode* Node : Nodes)
	{
		if (UUMSEDialogueGraphNode* DialogueNode = Cast<UUMSEDialogueGraphNode>(Node))
		{
			for (UEdGraphPin* Pin : DialogueNode->Pins)
			{
				if (Pin && Pin->Direction == EGPD_Output)
				{
					Pin->BreakAllPinLinks();
				}
			}
		}
	}

	for (UEdGraphNode* Node : Nodes)
	{
		UUMSEDialogueGraphNode* SourceNode = Cast<UUMSEDialogueGraphNode>(Node);
		if (!SourceNode)
		{
			continue;
		}

		auto LinkTo = [this, SourceNode](FName PinName, const FUMSEBranchKey& TargetKey)
		{
			UEdGraphPin* SourcePin = SourceNode->FindPin(PinName, EGPD_Output);
			if (!SourcePin)
			{
				return;
			}

			UUMSEDialogueGraphNode* TargetNode = FindNodeForBranch(TargetKey);
			if (!TargetNode)
			{
				return;
			}

			if (UEdGraphPin* TargetPin = TargetNode->FindPin(UMSEDialoguePinNames::Input, EGPD_Input))
			{
				SourcePin->MakeLinkTo(TargetPin);
			}
		};

		const int32 ReplyCount = SourceNode->GetReplyCount();
		for (int32 ReplyIndex = 0; ReplyIndex < ReplyCount; ++ReplyIndex)
		{
			FUMSEBranchKey Target;
			if (Document->GetReplyTarget(SourceNode->BranchKey, ReplyIndex, Target))
			{
				LinkTo(UMSEDialoguePinNames::MakeReplyPinName(ReplyIndex), Target);
			}
		}

		FUMSEBranchKey TimeoutTarget;
		if (Document->GetTimeoutTarget(SourceNode->BranchKey, TimeoutTarget))
		{
			LinkTo(UMSEDialoguePinNames::Timeout, TimeoutTarget);
		}
	}
}
