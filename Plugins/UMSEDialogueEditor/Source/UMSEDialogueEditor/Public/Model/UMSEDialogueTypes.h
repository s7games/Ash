// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UMSEDialogueTypes.generated.h"

/**
 * Identifies a single branch inside the dialogue's Branches array.
 *
 * UMSE stores branches as a TArray<S_Dialogue_Branch> and addresses them by array
 * index - `S_UMDS_DialogueReply::NextBranchIndex` and
 * `S_UMDS_DialogueTimeout::NextBranch` are indices into that array, and
 * BPO_DialogueBase::Get Branch validates them with Array_IsValidIndex.
 *
 * Because indices are positional, removing a branch renumbers every branch after it.
 * FUMSEDialogueDocument::RemoveBranch is responsible for remapping all inbound links
 * accordingly; nothing else may assume an index is stable across a removal.
 */
USTRUCT()
struct FUMSEBranchKey
{
	GENERATED_BODY()

	/** Index into the dialogue's Branches array. INDEX_NONE means "no link". */
	UPROPERTY()
	int32 Index = INDEX_NONE;

	FUMSEBranchKey() = default;

	explicit FUMSEBranchKey(int32 InIndex)
		: Index(InIndex)
	{
	}

	bool IsSet() const { return Index >= 0; }

	FString ToString() const
	{
		return IsSet() ? LexToString(Index) : TEXT("none");
	}

	FText ToText() const
	{
		return FText::FromString(ToString());
	}

	bool operator==(const FUMSEBranchKey& Other) const { return Index == Other.Index; }
	bool operator!=(const FUMSEBranchKey& Other) const { return Index != Other.Index; }
};

FORCEINLINE uint32 GetTypeHash(const FUMSEBranchKey& Key)
{
	return ::GetTypeHash(Key.Index);
}

/**
 * What changed in a dialogue document.
 *
 * Callers use this to update only what actually moved instead of rebuilding the whole
 * graph, which would destroy and recreate every node widget on screen.
 */
enum class EUMSEDialogueChange : uint8
{
	/** A branch was appended. The key is the new branch. */
	BranchAdded,

	/** A branch was removed. The key is the index it occupied; later keys shifted down. */
	BranchRemoved,

	/** A branch's contents changed in a way that affects its pins. */
	BranchModified,

	/**
	 * A link was made or broken. The key is the branch the link leads out of.
	 *
	 * No node and no pin changed - the user wired the graph and the document merely
	 * followed - so nothing needs rebuilding. It is raised because validation depends
	 * on the link topology: a branch nothing points at is an error, and that verdict
	 * has to keep up with the wire the designer just dragged.
	 */
	LinksChanged,

	/** Everything changed; the graph must be rebuilt from scratch. */
	Reloaded
};

/** Severity used by the validation panel. */
UENUM()
enum class EUMSEDialogueIssueSeverity : uint8
{
	Info,
	Warning,
	Error
};

/** A single problem found by FUMSEDialogueDocument::Validate. */
struct FUMSEDialogueIssue
{
	EUMSEDialogueIssueSeverity Severity = EUMSEDialogueIssueSeverity::Warning;

	/** Branch the issue belongs to; used to focus the graph when clicked. */
	FUMSEBranchKey Branch;

	/** Reply index within the branch, or INDEX_NONE when the issue is branch-wide. */
	int32 ReplyIndex = INDEX_NONE;

	FText Message;

	FUMSEDialogueIssue() = default;

	FUMSEDialogueIssue(EUMSEDialogueIssueSeverity InSeverity, const FUMSEBranchKey& InBranch, FText InMessage, int32 InReplyIndex = INDEX_NONE)
		: Severity(InSeverity)
		, Branch(InBranch)
		, ReplyIndex(InReplyIndex)
		, Message(MoveTemp(InMessage))
	{
	}
};
