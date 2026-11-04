// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraph.h"
#include "Model/UMSEDialogueTypes.h"
#include "UMSEDialogueEdGraph.generated.h"

class FUMSEDialogueDocument;
class UUMSEDialogueGraphNode;

/**
 * Transient graph mirroring a dialogue's branch map.
 *
 * Never saved: the graph is rebuilt from the document every time a dialogue is
 * opened, with node positions round-tripping through the branch's own
 * DialogueGraphPosition field. That keeps the plugin from having to store anything
 * inside UMSE's assets.
 */
UCLASS()
class UMSEDIALOGUEEDITOR_API UUMSEDialogueEdGraph : public UEdGraph
{
	GENERATED_BODY()

public:
	/** Attach the document this graph presents. */
	void SetDocument(const TSharedPtr<FUMSEDialogueDocument>& InDocument);

	TSharedPtr<FUMSEDialogueDocument> GetDocument() const { return Document; }

	/** Discard and recreate every node and link from the document. */
	void RebuildFromDocument();

	/** Recreate links only, leaving nodes and their positions alone. */
	void RefreshLinks();

	/** Create and register a node for one branch, without disturbing any other. */
	UUMSEDialogueGraphNode* CreateNodeForBranch(const FUMSEBranchKey& Key, bool bSelectNewNode);

	/**
	 * Remove the node for one branch and renumber the survivors.
	 *
	 * Branch keys are array indices, so deleting a branch shifts every later key down
	 * by one. Renumbering in place keeps the existing node widgets alive instead of
	 * rebuilding the graph.
	 */
	void RemoveNodeForBranch(const FUMSEBranchKey& RemovedKey);

	/** Node representing the given branch, or nullptr. */
	UUMSEDialogueGraphNode* FindNodeForBranch(const FUMSEBranchKey& Key) const;

	/**
	 * Suppresses document writes while the graph itself is being rebuilt, so
	 * programmatic pin changes are not mistaken for user edits.
	 */
	bool IsRebuilding() const { return bRebuilding; }
	void SetRebuilding(bool bInRebuilding) { bRebuilding = bInRebuilding; }

private:
	TSharedPtr<FUMSEDialogueDocument> Document;

	bool bRebuilding = false;
};

/**
 * RAII guard for UUMSEDialogueEdGraph::IsRebuilding.
 *
 * Declared outside the UCLASS body so UHT never has to parse a nested type.
 */
struct UMSEDIALOGUEEDITOR_API FUMSEDialogueGraphRebuildScope
{
	explicit FUMSEDialogueGraphRebuildScope(UUMSEDialogueEdGraph* InGraph);
	~FUMSEDialogueGraphRebuildScope();

	FUMSEDialogueGraphRebuildScope(const FUMSEDialogueGraphRebuildScope&) = delete;
	FUMSEDialogueGraphRebuildScope& operator=(const FUMSEDialogueGraphRebuildScope&) = delete;

private:
	UUMSEDialogueEdGraph* Graph = nullptr;
	bool bPrevious = false;
};
