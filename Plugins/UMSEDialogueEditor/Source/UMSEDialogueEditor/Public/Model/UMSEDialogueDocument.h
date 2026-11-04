// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Model/UMSEDialogueFieldMap.h"
#include "Model/UMSEDialogueTypes.h"
#include "UObject/GCObject.h"
#include "UObject/StructOnScope.h"
#include "UObject/WeakObjectPtr.h"

class UBlueprint;
struct FUMSEDialogueBranchPreset;

/**
 * In-memory, editable copy of one dialogue's Branches map.
 *
 * Each branch is held as an FStructOnScope allocated against the runtime-resolved
 * S_Dialogue_Branch type, which lets the details panel edit it natively without the
 * plugin ever declaring the struct in C++.
 *
 * FStructOnScope does not report its contents to the garbage collector, and branches
 * contain hard object references (facial/body AnimMontage). The document is therefore
 * an FGCObject and reports every branch's references itself - without this, a montage
 * assigned in the editor could be collected while the tool is still open.
 */
class UMSEDIALOGUEEDITOR_API FUMSEDialogueDocument
	: public FGCObject
	, public TSharedFromThis<FUMSEDialogueDocument>
{
public:
	FUMSEDialogueDocument() = default;
	virtual ~FUMSEDialogueDocument() override = default;

	FUMSEDialogueDocument(const FUMSEDialogueDocument&) = delete;
	FUMSEDialogueDocument& operator=(const FUMSEDialogueDocument&) = delete;

	//~ Begin FGCObject
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override;
	//~ End FGCObject

	// -------------------------------------------------------------------------
	// Lifecycle
	// -------------------------------------------------------------------------

	/** Reflect over the Blueprint's CDO and take an editable copy of every branch. */
	bool Load(UBlueprint* InBlueprint, FText& OutError);

	/**
	 * Write every branch back onto the CDO, transacted.
	 *
	 * @param bCompile      recompile the Blueprint afterwards, so the change reaches
	 *                      anything already referencing the class.
	 * @param bSavePackage  write the .uasset to disk. When false the asset is left
	 *                      dirty, which is what a Compile-without-Save should do.
	 */
	bool Save(FText& OutError, bool bCompile, bool bSavePackage);

	bool IsValid() const { return Fields.bIsValid && Blueprint.IsValid(); }
	bool IsDirty() const { return bDirty; }
	void MarkDirty() { bDirty = true; }

	UBlueprint* GetBlueprint() const { return Blueprint.Get(); }
	UObject* GetDialogueCDO() const { return DialogueCDO.Get(); }
	const FUMSEDialogueFieldMap& GetFields() const { return Fields; }

	// -------------------------------------------------------------------------
	// Branch access
	// -------------------------------------------------------------------------

	/** Keys 0..N-1, in array order. */
	const TArray<FUMSEBranchKey>& GetOrderedKeys() const { return OrderedKeys; }

	int32 GetBranchCount() const { return Branches.Num(); }
	bool HasBranch(const FUMSEBranchKey& Key) const { return Branches.IsValidIndex(Key.Index); }

	/** Shared with the details panel, which edits this memory in place. */
	TSharedPtr<FStructOnScope> GetBranchStruct(const FUMSEBranchKey& Key) const;

	/** The branch treated as the dialogue's entry point. */
	FUMSEBranchKey GetEntryKey() const;

	// --- Display ---

	FName GetBranchUID(const FUMSEBranchKey& Key) const;
	FName GetSpeakerUIDTag(const FUMSEBranchKey& Key) const;
	FText GetSpeakerName(const FUMSEBranchKey& Key) const;

	/** Number of Speaker Data entries, i.e. how many gender variants are authored. */
	int32 GetSpeakerDataCount(const FUMSEBranchKey& Key) const;

	/** Spoken text of the first populated gender entry, for the node body preview. */
	FText GetPreviewSpokenText(const FUMSEBranchKey& Key) const;

	int32 GetReplyCount(const FUMSEBranchKey& Key) const;
	FText GetReplyText(const FUMSEBranchKey& Key, int32 ReplyIndex) const;

	/** True when this branch has a timeout configured with a positive duration. */
	bool HasTimeout(const FUMSEBranchKey& Key) const;

	/**
	 * True when the branch has no player replies.
	 *
	 * ReplyTimeout::NextBranch means two different things depending on this. With
	 * replies present it is a timeout target - where the conversation goes if the
	 * player does not answer in time, which only applies when a positive duration is
	 * set. With no replies there is nothing to wait for, so the same field is simply
	 * the branch to continue to once the line finishes.
	 */
	bool IsContinueBranch(const FUMSEBranchKey& Key) const;

	/**
	 * True when the branch should expose a second output pin at all.
	 *
	 *   Reply Timeout >= 0            -> "On Timeout"
	 *   Reply Timeout < 0, no replies -> "Continue"
	 *   Reply Timeout < 0, has replies-> no pin; the player must choose a reply, and
	 *                                    a timeout target could never fire.
	 */
	bool HasFallthroughPin(const FUMSEBranchKey& Key) const;

	// --- Links ---

	/** @return false when the reply points at a branch that does not exist. */
	bool GetReplyTarget(const FUMSEBranchKey& Key, int32 ReplyIndex, FUMSEBranchKey& OutTarget) const;

	/**
	 * Resolves the branch reached from the Continue / On Timeout pin.
	 *
	 * @return false when there is no such link.
	 */
	bool GetTimeoutTarget(const FUMSEBranchKey& Key, FUMSEBranchKey& OutTarget) const;

	/**
	 * Short label identifying a branch in messages, since branch indices are an
	 * implementation detail the designer never sees.
	 */
	FText GetBranchDisplayLabel(const FUMSEBranchKey& Key) const;

	/** Raw stored value, whether or not it resolves. Used by validation. */
	bool GetRawReplyTarget(const FUMSEBranchKey& Key, int32 ReplyIndex, FUMSEBranchKey& OutTarget) const;

	/** Raw stored timeout target index, whether or not it resolves. */
	int32 GetRawTimeoutTargetIndex(const FUMSEBranchKey& Key) const;

	/** Configured timeout duration; UMSE uses -1 to mean "no wait". */
	double GetTimeoutSeconds(const FUMSEBranchKey& Key) const;

	// --- Layout ---

	FVector2D GetGraphPosition(const FUMSEBranchKey& Key) const;
	void SetGraphPosition(const FUMSEBranchKey& Key, const FVector2D& Position);

	// -------------------------------------------------------------------------
	// Mutation
	// -------------------------------------------------------------------------

	void SetReplyTarget(const FUMSEBranchKey& Key, int32 ReplyIndex, const FUMSEBranchKey& Target);
	void ClearReplyTarget(const FUMSEBranchKey& Key, int32 ReplyIndex);
	void SetTimeoutTarget(const FUMSEBranchKey& Key, const FUMSEBranchKey& Target);
	void ClearTimeoutTarget(const FUMSEBranchKey& Key);

	/** Creates an empty branch with a fresh key. */
	FUMSEBranchKey AddBranch(const FVector2D& Position);

	/**
	 * Creates a branch pre-filled from a preset - speaker tag plus one Speaker Data
	 * entry carrying a placeholder line.
	 */
	FUMSEBranchKey AddBranchFromPreset(const FVector2D& Position, const FUMSEDialogueBranchPreset& Preset);

	/** Duplicates an existing branch, including its replies, under a fresh key. */
	FUMSEBranchKey DuplicateBranch(const FUMSEBranchKey& Source, const FVector2D& Position);

	/**
	 * Removes the branch, clears every inbound link that pointed at it, and
	 * decrements every link targeting a later branch.
	 *
	 * Branches live in an array, so removing one renumbers all of its successors.
	 * Skipping the remap would silently repoint conversations at the wrong lines.
	 */
	bool RemoveBranch(const FUMSEBranchKey& Key);

	/** @return index of the new reply, or INDEX_NONE. */
	int32 AddReply(const FUMSEBranchKey& Key);
	bool RemoveReply(const FUMSEBranchKey& Key, int32 ReplyIndex);

	// -------------------------------------------------------------------------
	// Tools
	// -------------------------------------------------------------------------

	/** Breadth-first columns from the entry branch; orphans are parked to the right. */
	void AutoLayout();

	/** True when every branch sits at the origin, i.e. layout was never authored. */
	bool AreAllPositionsUnset() const;

	void Validate(TArray<FUMSEDialogueIssue>& OutIssues) const;

	/**
	 * Raised when the document changes, describing exactly what changed so listeners
	 * can update incrementally rather than rebuilding the whole graph.
	 */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnDocumentChanged, EUMSEDialogueChange, FUMSEBranchKey);
	FOnDocumentChanged& OnDocumentChanged() { return DocumentChangedEvent; }

private:
	/** Reads a link field (reply target / timeout target) as a branch key. */
	FUMSEBranchKey ReadLink(const FProperty* LinkProperty, const void* Container) const;
	void WriteLink(const FProperty* LinkProperty, void* Container, const FUMSEBranchKey& Target) const;

	/**
	 * WriteLink, but only when the stored value differs.
	 *
	 * @return true when the link actually moved, i.e. when the change is worth
	 *         dirtying the asset and re-validating for.
	 */
	bool ApplyLink(const FProperty* LinkProperty, void* Container, const FUMSEBranchKey& Target);

	uint8* GetBranchMemory(const FUMSEBranchKey& Key) const;

	/** Element address of a reply within a branch's PlayerReplies array. */
	uint8* GetReplyMemory(const FUMSEBranchKey& Key, int32 ReplyIndex) const;

	/**
	 * Applies Remap to every reply target and timeout target in the dialogue.
	 * Remap receives the current target and returns the replacement.
	 */
	void RemapAllLinks(TFunctionRef<FUMSEBranchKey(FUMSEBranchKey)> Remap);

	/**
	 * Clears every link whose target index is ValidCount or higher.
	 *
	 * Called after appending a branch, with the count from before the append: indices
	 * that used to be out of range meant "no link", and must not become live wires
	 * just because the array grew.
	 */
	void DropLinksBeyond(int32 ValidCount);

	/** Refresh OrderedKeys to match the current branch count. */
	void RebuildOrderedKeys();

	FUMSEDialogueFieldMap Fields;

	TWeakObjectPtr<UBlueprint> Blueprint;
	TWeakObjectPtr<UObject> DialogueCDO;

	/** Editable copies, in the same order as the dialogue's Branches array. */
	TArray<TSharedPtr<FStructOnScope>> Branches;

	/** Cached 0..N-1 so callers can iterate without constructing keys. */
	TArray<FUMSEBranchKey> OrderedKeys;

	FOnDocumentChanged DocumentChangedEvent;

	bool bDirty = false;
};
