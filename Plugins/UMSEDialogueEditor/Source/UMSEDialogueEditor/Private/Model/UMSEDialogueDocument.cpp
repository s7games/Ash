// Copyright Dreamrise Studios. All Rights Reserved.

#include "Model/UMSEDialogueDocument.h"

#include "Engine/Blueprint.h"
#include "FileHelpers.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "ScopedTransaction.h"
#include "UMSEDialogueEditorLog.h"
#include "UMSEDialogueEditorSettings.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "UMSEDialogueDocument"

// ---------------------------------------------------------------------------
// FGCObject
// ---------------------------------------------------------------------------

void FUMSEDialogueDocument::AddReferencedObjects(FReferenceCollector& Collector)
{
	// Keep the resolved struct types alive for as long as we hold instances of them.
	if (Fields.BranchStruct)
	{
		Collector.AddReferencedObject(Fields.BranchStruct);
	}

	// FStructOnScope does not participate in GC. Branches hold hard references
	// (facial/body AnimMontage), so report them explicitly or they can be collected
	// out from under an open editor.
	if (Fields.BranchStruct)
	{
		for (const TSharedPtr<FStructOnScope>& Branch : Branches)
		{
			if (Branch.IsValid() && Branch->IsValid())
			{
				Collector.AddPropertyReferencesWithStructARO(Fields.BranchStruct, Branch->GetStructMemory());
			}
		}
	}
}

FString FUMSEDialogueDocument::GetReferencerName() const
{
	const UBlueprint* BP = Blueprint.Get();
	return FString::Printf(TEXT("FUMSEDialogueDocument(%s)"), BP ? *BP->GetName() : TEXT("none"));
}

// ---------------------------------------------------------------------------
// Link marshalling
// ---------------------------------------------------------------------------

FUMSEBranchKey FUMSEDialogueDocument::ReadLink(const FProperty* LinkProperty, const void* Container) const
{
	if (!LinkProperty || !Container)
	{
		return FUMSEBranchKey();
	}

	const void* ValuePtr = LinkProperty->ContainerPtrToValuePtr<void>(Container);
	return FUMSEBranchKey(static_cast<int32>(FUMSEDialogueFieldMap::ReadNumericAt(LinkProperty, ValuePtr)));
}

void FUMSEDialogueDocument::WriteLink(const FProperty* LinkProperty, void* Container, const FUMSEBranchKey& Target) const
{
	if (!LinkProperty || !Container)
	{
		return;
	}

	void* ValuePtr = LinkProperty->ContainerPtrToValuePtr<void>(Container);
	FUMSEDialogueFieldMap::WriteNumericAt(LinkProperty, ValuePtr, Target.Index);
}

void FUMSEDialogueDocument::RebuildOrderedKeys()
{
	OrderedKeys.Reset(Branches.Num());
	for (int32 Index = 0; Index < Branches.Num(); ++Index)
	{
		OrderedKeys.Emplace(Index);
	}
}

void FUMSEDialogueDocument::RemapAllLinks(TFunctionRef<FUMSEBranchKey(FUMSEBranchKey)> Remap)
{
	for (int32 BranchIndex = 0; BranchIndex < Branches.Num(); ++BranchIndex)
	{
		const FUMSEBranchKey Key(BranchIndex);

		uint8* BranchMemory = GetBranchMemory(Key);
		if (!BranchMemory)
		{
			continue;
		}

		if (Fields.PlayerReplies && Fields.ReplyNextBranch)
		{
			FScriptArrayHelper Helper(Fields.PlayerReplies, Fields.PlayerReplies->ContainerPtrToValuePtr<void>(BranchMemory));
			for (int32 ReplyIndex = 0; ReplyIndex < Helper.Num(); ++ReplyIndex)
			{
				uint8* ReplyMemory = Helper.GetElementPtr(ReplyIndex);
				const FUMSEBranchKey Current = ReadLink(Fields.ReplyNextBranch, ReplyMemory);
				WriteLink(Fields.ReplyNextBranch, ReplyMemory, Remap(Current));
			}
		}

		if (Fields.ReplyTimeout && Fields.TimeoutNextBranch)
		{
			void* TimeoutMemory = Fields.ReplyTimeout->ContainerPtrToValuePtr<void>(BranchMemory);
			const FUMSEBranchKey Current = ReadLink(Fields.TimeoutNextBranch, TimeoutMemory);
			WriteLink(Fields.TimeoutNextBranch, TimeoutMemory, Remap(Current));
		}
	}
}

void FUMSEDialogueDocument::DropLinksBeyond(int32 ValidCount)
{
	// Targets are positional and a target the runtime's Array_IsValidIndex rejects is
	// no link at all - in the editor and in play alike. Appending a branch makes those
	// indices address something real again, so a dialogue carrying a stale value would
	// silently wire an existing branch to the branch the designer has just created.
	// Only links that were already dead are touched.
	RemapAllLinks([ValidCount](FUMSEBranchKey Target) -> FUMSEBranchKey
	{
		return Target.Index >= ValidCount ? FUMSEBranchKey() : Target;
	});
}

// ---------------------------------------------------------------------------
// Memory access
// ---------------------------------------------------------------------------

uint8* FUMSEDialogueDocument::GetBranchMemory(const FUMSEBranchKey& Key) const
{
	if (!Branches.IsValidIndex(Key.Index))
	{
		return nullptr;
	}

	const TSharedPtr<FStructOnScope>& Branch = Branches[Key.Index];
	if (!Branch.IsValid() || !Branch->IsValid())
	{
		return nullptr;
	}

	return Branch->GetStructMemory();
}

uint8* FUMSEDialogueDocument::GetReplyMemory(const FUMSEBranchKey& Key, int32 ReplyIndex) const
{
	uint8* BranchMemory = GetBranchMemory(Key);
	if (!BranchMemory || !Fields.PlayerReplies || ReplyIndex < 0)
	{
		return nullptr;
	}

	FScriptArrayHelper Helper(Fields.PlayerReplies, Fields.PlayerReplies->ContainerPtrToValuePtr<void>(BranchMemory));
	if (!Helper.IsValidIndex(ReplyIndex))
	{
		return nullptr;
	}

	return Helper.GetElementPtr(ReplyIndex);
}

TSharedPtr<FStructOnScope> FUMSEDialogueDocument::GetBranchStruct(const FUMSEBranchKey& Key) const
{
	return Branches.IsValidIndex(Key.Index) ? Branches[Key.Index] : nullptr;
}

// ---------------------------------------------------------------------------
// Load
// ---------------------------------------------------------------------------

bool FUMSEDialogueDocument::Load(UBlueprint* InBlueprint, FText& OutError)
{
	Branches.Reset();
	OrderedKeys.Reset();
	bDirty = false;

	if (!InBlueprint)
	{
		OutError = LOCTEXT("NoBlueprint", "No dialogue Blueprint supplied.");
		return false;
	}

	Blueprint = InBlueprint;

	UClass* GeneratedClass = InBlueprint->GeneratedClass;
	if (!GeneratedClass)
	{
		OutError = LOCTEXT("NoGeneratedClass", "This Blueprint has not been compiled yet, so it has no generated class to read.");
		return false;
	}

	UObject* CDO = GeneratedClass->GetDefaultObject();
	if (!CDO)
	{
		OutError = LOCTEXT("NoCDO", "Could not resolve the Blueprint's class default object.");
		return false;
	}
	DialogueCDO = CDO;

	if (!Fields.Resolve(GeneratedClass, OutError))
	{
		return false;
	}

	// Take a private copy of every branch so edits are cancellable and the CDO is
	// only touched on an explicit save.
	void* ArrayContainer = Fields.BranchesProp->ContainerPtrToValuePtr<void>(CDO);
	FScriptArrayHelper ArrayHelper(Fields.BranchesProp, ArrayContainer);

	Branches.Reserve(ArrayHelper.Num());

	for (int32 Index = 0; Index < ArrayHelper.Num(); ++Index)
	{
		const uint8* ElementPtr = ArrayHelper.GetElementPtr(Index);
		if (!ElementPtr)
		{
			continue;
		}

		TSharedPtr<FStructOnScope> Copy = MakeShared<FStructOnScope>(Fields.BranchStruct);
		Fields.BranchStruct->CopyScriptStruct(Copy->GetStructMemory(), ElementPtr);

		Branches.Add(Copy);
	}

	RebuildOrderedKeys();

	if (UUMSEDialogueEditorSettings::Get().bAutoLayoutWhenPositionsUnset && AreAllPositionsUnset())
	{
		UE_LOG(LogUMSEDialogueEditor, Log,
			TEXT("'%s' has no authored node positions; running auto-layout."), *InBlueprint->GetName());
		AutoLayout();

		// Auto-layout on open is a presentation fix, not a user edit. Leaving the
		// document clean means simply opening a dialogue never prompts to save,
		// but the positions still persist once a real edit is made.
		bDirty = false;
	}

	return true;
}

// ---------------------------------------------------------------------------
// Save
// ---------------------------------------------------------------------------

bool FUMSEDialogueDocument::Save(FText& OutError, bool bCompile, bool bSavePackage)
{
	UBlueprint* BP = Blueprint.Get();
	UObject* CDO = DialogueCDO.Get();

	if (!BP || !CDO || !Fields.bIsValid)
	{
		OutError = LOCTEXT("SaveInvalid", "The dialogue is no longer loaded; reopen the editor and try again.");
		return false;
	}

	{
		const FScopedTransaction Transaction(LOCTEXT("SaveDialogueTransaction", "Edit Dialogue Graph"));

		CDO->SetFlags(RF_Transactional);
		CDO->Modify();
		BP->Modify();

		void* ArrayContainer = Fields.BranchesProp->ContainerPtrToValuePtr<void>(CDO);
		FScriptArrayHelper ArrayHelper(Fields.BranchesProp, ArrayContainer);

		// Resize rather than empty-and-append so element order - which is the branch
		// numbering the runtime relies on - is exactly what the editor shows.
		ArrayHelper.Resize(Branches.Num());

		for (int32 Index = 0; Index < Branches.Num(); ++Index)
		{
			const TSharedPtr<FStructOnScope>& Source = Branches[Index];
			if (!Source.IsValid() || !Source->IsValid())
			{
				continue;
			}

			Fields.BranchStruct->CopyScriptStruct(ArrayHelper.GetElementPtr(Index), Source->GetStructMemory());
		}

		FPropertyChangedEvent PropertyChangedEvent(Fields.BranchesProp);
		CDO->PostEditChangeProperty(PropertyChangedEvent);

		FBlueprintEditorUtils::MarkBlueprintAsModified(BP);
	}

	if (bCompile)
	{
		FKismetEditorUtilities::CompileBlueprint(BP);

		// Compiling regenerates the class, so the cached CDO and every resolved
		// FProperty are stale. Re-resolve before anything touches them again.
		if (UClass* Regenerated = BP->GeneratedClass)
		{
			DialogueCDO = Regenerated->GetDefaultObject();

			FText ResolveError;
			if (!Fields.Resolve(Regenerated, ResolveError))
			{
				OutError = ResolveError;
				return false;
			}
		}
	}

	if (bSavePackage)
	{
		if (UPackage* Package = BP->GetOutermost())
		{
			TArray<UPackage*> PackagesToSave;
			PackagesToSave.Add(Package);

			const bool bSaved = UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, /*bOnlyDirty*/ false);
			if (!bSaved)
			{
				OutError = FText::Format(
					LOCTEXT("PackageSaveFailed", "Branches were written to '{0}', but saving the package failed. The asset is still dirty - save it from the Content Browser."),
					FText::FromString(BP->GetName()));

				// The in-memory edit succeeded, so drop the dirty flag; only the
				// on-disk write failed and the caller reports that.
				bDirty = false;
				return false;
			}
		}
	}

	bDirty = false;
	return true;
}

// ---------------------------------------------------------------------------
// Display accessors
// ---------------------------------------------------------------------------

FName FUMSEDialogueDocument::GetBranchUID(const FUMSEBranchKey& Key) const
{
	const uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.BranchUID)
	{
		return NAME_None;
	}

	if (const FNameProperty* NameProp = CastField<FNameProperty>(Fields.BranchUID))
	{
		return NameProp->GetPropertyValue(Fields.BranchUID->ContainerPtrToValuePtr<void>(Branch));
	}

	return NAME_None;
}

FName FUMSEDialogueDocument::GetSpeakerUIDTag(const FUMSEBranchKey& Key) const
{
	const uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.SpeakerUIDTag)
	{
		return NAME_None;
	}

	if (const FNameProperty* NameProperty = CastField<FNameProperty>(Fields.SpeakerUIDTag))
	{
		return NameProperty->GetPropertyValue(Fields.SpeakerUIDTag->ContainerPtrToValuePtr<void>(Branch));
	}

	const FText AsText = FUMSEDialogueFieldMap::ReadTextLike(Fields.SpeakerUIDTag, Branch);
	return AsText.IsEmpty() ? NAME_None : FName(*AsText.ToString());
}

int32 FUMSEDialogueDocument::GetSpeakerDataCount(const FUMSEBranchKey& Key) const
{
	const uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.SpeakerData)
	{
		return 0;
	}

	FScriptMapHelper Helper(Fields.SpeakerData, Fields.SpeakerData->ContainerPtrToValuePtr<void>(Branch));
	return Helper.Num();
}

FText FUMSEDialogueDocument::GetSpeakerName(const FUMSEBranchKey& Key) const
{
	const uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.SpeakerName)
	{
		return FText::GetEmpty();
	}

	return FUMSEDialogueFieldMap::ReadTextLike(Fields.SpeakerName, Branch);
}

FText FUMSEDialogueDocument::GetPreviewSpokenText(const FUMSEBranchKey& Key) const
{
	const uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.SpeakerData || !Fields.SpokenText)
	{
		return FText::GetEmpty();
	}

	// SpeakerData is keyed by gender; the node preview shows the first populated
	// entry rather than trying to render every variant.
	FScriptMapHelper Helper(Fields.SpeakerData, Fields.SpeakerData->ContainerPtrToValuePtr<void>(Branch));

	for (FScriptMapHelper::FIterator It = Helper.CreateIterator(); It; ++It)
	{
		const uint8* SpeakMemory = Helper.GetValuePtr(It);
		if (!SpeakMemory)
		{
			continue;
		}

		const FText Text = FUMSEDialogueFieldMap::ReadTextLike(Fields.SpokenText, SpeakMemory);

		if (!Text.IsEmpty())
		{
			return Text;
		}
	}

	return FText::GetEmpty();
}

int32 FUMSEDialogueDocument::GetReplyCount(const FUMSEBranchKey& Key) const
{
	const uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.PlayerReplies)
	{
		return 0;
	}

	FScriptArrayHelper Helper(Fields.PlayerReplies, Fields.PlayerReplies->ContainerPtrToValuePtr<void>(Branch));
	return Helper.Num();
}

FText FUMSEDialogueDocument::GetReplyText(const FUMSEBranchKey& Key, int32 ReplyIndex) const
{
	const uint8* Reply = GetReplyMemory(Key, ReplyIndex);
	if (!Reply || !Fields.ReplyText)
	{
		return FText::GetEmpty();
	}

	return FUMSEDialogueFieldMap::ReadTextLike(Fields.ReplyText, Reply);
}

FText FUMSEDialogueDocument::GetBranchDisplayLabel(const FUMSEBranchKey& Key) const
{
	const FName UID = GetBranchUID(Key);
	if (!UID.IsNone())
	{
		return FText::FromName(UID);
	}

	const FText Speaker = GetSpeakerName(Key);
	if (!Speaker.IsEmpty())
	{
		return Speaker;
	}

	return NSLOCTEXT("UMSEDialogueDocument", "UnnamedBranchLabel", "Untitled branch");
}

bool FUMSEDialogueDocument::IsContinueBranch(const FUMSEBranchKey& Key) const
{
	// Continue only when there is nothing to wait on at all: no replies to answer and
	// no timeout configured.
	return Branches.IsValidIndex(Key.Index)
		&& GetReplyCount(Key) == 0
		&& !HasTimeout(Key);
}

bool FUMSEDialogueDocument::HasFallthroughPin(const FUMSEBranchKey& Key) const
{
	if (!Branches.IsValidIndex(Key.Index))
	{
		return false;
	}

	// A timeout can fire, so it needs a pin. With no replies the line has to continue
	// somewhere, so that needs one too. Replies with no timeout need neither: the
	// conversation waits on the player and a timeout target could never be reached.
	return HasTimeout(Key) || GetReplyCount(Key) == 0;
}

bool FUMSEDialogueDocument::HasTimeout(const FUMSEBranchKey& Key) const
{
	const uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.ReplyTimeout || !Fields.TimeoutSeconds)
	{
		return false;
	}

	// A timeout of zero is still a timeout (it fires immediately). Negative means
	// none is configured, which is the struct default.
	const void* TimeoutMemory = Fields.ReplyTimeout->ContainerPtrToValuePtr<void>(Branch);
	return FUMSEDialogueFieldMap::ReadReal(Fields.TimeoutSeconds, TimeoutMemory) >= 0.0;
}

// ---------------------------------------------------------------------------
// Links
// ---------------------------------------------------------------------------

bool FUMSEDialogueDocument::GetRawReplyTarget(const FUMSEBranchKey& Key, int32 ReplyIndex, FUMSEBranchKey& OutTarget) const
{
	const uint8* Reply = GetReplyMemory(Key, ReplyIndex);
	if (!Reply || !Fields.ReplyNextBranch)
	{
		return false;
	}

	OutTarget = ReadLink(Fields.ReplyNextBranch, Reply);
	return true;
}

bool FUMSEDialogueDocument::GetReplyTarget(const FUMSEBranchKey& Key, int32 ReplyIndex, FUMSEBranchKey& OutTarget) const
{
	FUMSEBranchKey Raw;
	if (!GetRawReplyTarget(Key, ReplyIndex, Raw))
	{
		return false;
	}

	// A link exists precisely when the stored index addresses a real branch, which
	// mirrors the Array_IsValidIndex check BPO_DialogueBase performs at runtime.
	if (!Branches.IsValidIndex(Raw.Index))
	{
		return false;
	}

	OutTarget = Raw;
	return true;
}

int32 FUMSEDialogueDocument::GetRawTimeoutTargetIndex(const FUMSEBranchKey& Key) const
{
	const uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.ReplyTimeout || !Fields.TimeoutNextBranch)
	{
		return INDEX_NONE;
	}

	const void* TimeoutMemory = Fields.ReplyTimeout->ContainerPtrToValuePtr<void>(Branch);
	return ReadLink(Fields.TimeoutNextBranch, TimeoutMemory).Index;
}

double FUMSEDialogueDocument::GetTimeoutSeconds(const FUMSEBranchKey& Key) const
{
	const uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.ReplyTimeout || !Fields.TimeoutSeconds)
	{
		return 0.0;
	}

	const void* TimeoutMemory = Fields.ReplyTimeout->ContainerPtrToValuePtr<void>(Branch);
	return FUMSEDialogueFieldMap::ReadReal(Fields.TimeoutSeconds, TimeoutMemory);
}

bool FUMSEDialogueDocument::GetTimeoutTarget(const FUMSEBranchKey& Key, FUMSEBranchKey& OutTarget) const
{
	const uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.ReplyTimeout || !Fields.TimeoutNextBranch)
	{
		return false;
	}

	// No pin means no reachable link, so nothing is reported here either.
	if (!HasFallthroughPin(Key))
	{
		return false;
	}

	// Whether the pin reads "On Timeout" or "Continue", it stores the same field and
	// the link rule is identical: 0 is a genuine link to the first branch, and -1 (or
	// any other out-of-range index) means no link - the same Array_IsValidIndex check
	// the runtime performs.
	const void* TimeoutMemory = Fields.ReplyTimeout->ContainerPtrToValuePtr<void>(Branch);
	const FUMSEBranchKey Raw = ReadLink(Fields.TimeoutNextBranch, TimeoutMemory);

	if (!Branches.IsValidIndex(Raw.Index))
	{
		return false;
	}

	OutTarget = Raw;
	return true;
}

bool FUMSEDialogueDocument::ApplyLink(const FProperty* LinkProperty, void* Container, const FUMSEBranchKey& Target)
{
	// Breaking links in bulk - deleting a node, say - re-writes plenty of pins that
	// were already unlinked. Reporting those as changes would dirty the asset for
	// nothing and re-run validation once per pin.
	if (ReadLink(LinkProperty, Container) == Target)
	{
		return false;
	}

	WriteLink(LinkProperty, Container, Target);
	return true;
}

void FUMSEDialogueDocument::SetReplyTarget(const FUMSEBranchKey& Key, int32 ReplyIndex, const FUMSEBranchKey& Target)
{
	uint8* Reply = GetReplyMemory(Key, ReplyIndex);
	if (!Reply || !Fields.ReplyNextBranch)
	{
		return;
	}

	if (!ApplyLink(Fields.ReplyNextBranch, Reply, Target))
	{
		return;
	}

	MarkDirty();
	DocumentChangedEvent.Broadcast(EUMSEDialogueChange::LinksChanged, Key);
}

void FUMSEDialogueDocument::ClearReplyTarget(const FUMSEBranchKey& Key, int32 ReplyIndex)
{
	SetReplyTarget(Key, ReplyIndex, FUMSEBranchKey());
}

void FUMSEDialogueDocument::SetTimeoutTarget(const FUMSEBranchKey& Key, const FUMSEBranchKey& Target)
{
	uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.ReplyTimeout || !Fields.TimeoutNextBranch)
	{
		return;
	}

	void* TimeoutMemory = Fields.ReplyTimeout->ContainerPtrToValuePtr<void>(Branch);
	if (!ApplyLink(Fields.TimeoutNextBranch, TimeoutMemory, Target))
	{
		return;
	}

	MarkDirty();
	DocumentChangedEvent.Broadcast(EUMSEDialogueChange::LinksChanged, Key);
}

void FUMSEDialogueDocument::ClearTimeoutTarget(const FUMSEBranchKey& Key)
{
	SetTimeoutTarget(Key, FUMSEBranchKey());
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

FVector2D FUMSEDialogueDocument::GetGraphPosition(const FUMSEBranchKey& Key) const
{
	const uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.GraphPosition)
	{
		return FVector2D::ZeroVector;
	}

	const void* Vector = Fields.GraphPosition->ContainerPtrToValuePtr<void>(Branch);
	return FVector2D(
		FUMSEDialogueFieldMap::ReadReal(Fields.GraphPositionX, Vector),
		FUMSEDialogueFieldMap::ReadReal(Fields.GraphPositionY, Vector));
}

void FUMSEDialogueDocument::SetGraphPosition(const FUMSEBranchKey& Key, const FVector2D& Position)
{
	uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.GraphPosition || !Fields.GraphPositionX || !Fields.GraphPositionY)
	{
		return;
	}

	void* Vector = Fields.GraphPosition->ContainerPtrToValuePtr<void>(Branch);

	auto WriteComponent = [](const FProperty* Property, void* Container, double Value)
	{
		if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property))
		{
			NumericProperty->SetFloatingPointPropertyValue(
				Property->ContainerPtrToValuePtr<void>(Container), Value);
		}
	};

	WriteComponent(Fields.GraphPositionX, Vector, Position.X);
	WriteComponent(Fields.GraphPositionY, Vector, Position.Y);

	MarkDirty();
}

bool FUMSEDialogueDocument::AreAllPositionsUnset() const
{
	if (!Fields.GraphPosition)
	{
		return false;
	}

	for (const FUMSEBranchKey& Key : OrderedKeys)
	{
		if (!GetGraphPosition(Key).IsNearlyZero())
		{
			return false;
		}
	}

	return true;
}

FUMSEBranchKey FUMSEDialogueDocument::GetEntryKey() const
{
	if (Branches.Num() == 0)
	{
		return FUMSEBranchKey();
	}

	const FUMSEBranchKey Configured(static_cast<int32>(UUMSEDialogueEditorSettings::Get().EntryBranchKey));
	if (Branches.IsValidIndex(Configured.Index))
	{
		return Configured;
	}

	return FUMSEBranchKey(0);
}

void FUMSEDialogueDocument::AutoLayout()
{
	if (OrderedKeys.Num() == 0 || !Fields.GraphPosition)
	{
		return;
	}

	const UUMSEDialogueEditorSettings& Settings = UUMSEDialogueEditorSettings::Get();
	const double ColumnWidth = static_cast<double>(Settings.AutoLayoutColumnWidth);
	const double RowHeight = static_cast<double>(Settings.AutoLayoutRowHeight);

	// Breadth-first from the entry branch: depth becomes the column, order of
	// discovery within a depth becomes the row.
	TMap<FUMSEBranchKey, int32> Depth;
	Depth.Reserve(OrderedKeys.Num());

	TArray<FUMSEBranchKey> Queue;
	Queue.Reserve(OrderedKeys.Num());

	const FUMSEBranchKey Entry = GetEntryKey();
	if (Branches.IsValidIndex(Entry.Index))
	{
		Depth.Add(Entry, 0);
		Queue.Add(Entry);
	}

	for (int32 Cursor = 0; Cursor < Queue.Num(); ++Cursor)
	{
		const FUMSEBranchKey Current = Queue[Cursor];
		const int32 NextDepth = Depth[Current] + 1;

		auto Visit = [&Depth, &Queue, NextDepth](const FUMSEBranchKey& Target)
		{
			if (!Depth.Contains(Target))
			{
				Depth.Add(Target, NextDepth);
				Queue.Add(Target);
			}
		};

		const int32 ReplyCount = GetReplyCount(Current);
		for (int32 ReplyIndex = 0; ReplyIndex < ReplyCount; ++ReplyIndex)
		{
			FUMSEBranchKey Target;
			if (GetReplyTarget(Current, ReplyIndex, Target))
			{
				Visit(Target);
			}
		}

		FUMSEBranchKey TimeoutTarget;
		if (GetTimeoutTarget(Current, TimeoutTarget))
		{
			Visit(TimeoutTarget);
		}
	}

	// Anything unreachable is parked one column past the deepest reachable node so
	// it is visible and obviously separate rather than hidden under the graph.
	int32 MaxDepth = 0;
	for (const TPair<FUMSEBranchKey, int32>& Pair : Depth)
	{
		MaxDepth = FMath::Max(MaxDepth, Pair.Value);
	}

	const int32 OrphanColumn = Depth.Num() > 0 ? MaxDepth + 2 : 0;
	for (const FUMSEBranchKey& Key : OrderedKeys)
	{
		if (!Depth.Contains(Key))
		{
			Depth.Add(Key, OrphanColumn);
		}
	}


	// Assign rows per column, following OrderedKeys so layout is deterministic.
	TMap<int32, int32> RowCursor;
	for (const FUMSEBranchKey& Key : OrderedKeys)
	{
		const int32 Column = Depth[Key];
		int32& Row = RowCursor.FindOrAdd(Column);

		SetGraphPosition(Key, FVector2D(Column * ColumnWidth, Row * RowHeight));
		++Row;
	}

	MarkDirty();
}

// ---------------------------------------------------------------------------
// Mutation
// ---------------------------------------------------------------------------

FUMSEBranchKey FUMSEDialogueDocument::AddBranch(const FVector2D& Position)
{
	if (!Fields.bIsValid || !Fields.BranchStruct)
	{
		return FUMSEBranchKey();
	}

	// FStructOnScope's constructor runs InitializeStruct, so defaults declared on the
	// Blueprint struct are honoured.
	TSharedPtr<FStructOnScope> NewBranch = MakeShared<FStructOnScope>(Fields.BranchStruct);

	const int32 PreviousCount = Branches.Num();
	const FUMSEBranchKey NewKey(Branches.Add(NewBranch));
	RebuildOrderedKeys();

	if (uint8* BranchMemory = GetBranchMemory(NewKey))
	{
		// S_Dialogue_Branch is authored with a default PlayerReplies of "(())" - an
		// array holding one blank element - so a new branch would otherwise arrive with
		// a phantom empty answer, and with replies present it would lose its Continue
		// pin.
		if (Fields.PlayerReplies)
		{
			FScriptArrayHelper Helper(Fields.PlayerReplies, Fields.PlayerReplies->ContainerPtrToValuePtr<void>(BranchMemory));
			Helper.EmptyValues();
		}

		// Likewise the timeout defaults to NextBranch=0, which would silently point a
		// brand new branch at the entry branch. Written directly rather than through
		// ClearTimeoutTarget: this is initialising a branch that does not exist on
		// screen yet, not the designer breaking a link, so it must not raise
		// LinksChanged.
		if (Fields.ReplyTimeout && Fields.TimeoutNextBranch)
		{
			WriteLink(Fields.TimeoutNextBranch,
				Fields.ReplyTimeout->ContainerPtrToValuePtr<void>(BranchMemory), FUMSEBranchKey());
		}
	}

	DropLinksBeyond(PreviousCount);
	SetGraphPosition(NewKey, Position);

	MarkDirty();
	DocumentChangedEvent.Broadcast(EUMSEDialogueChange::BranchAdded, NewKey);

	return NewKey;
}

FUMSEBranchKey FUMSEDialogueDocument::AddBranchFromPreset(
	const FVector2D& Position, const FUMSEDialogueBranchPreset& Preset)
{
	const FUMSEBranchKey NewKey = AddBranch(Position);

	uint8* BranchMemory = GetBranchMemory(NewKey);
	if (!BranchMemory)
	{
		return NewKey;
	}

	// --- Speaker tag ---------------------------------------------------------
	if (Fields.SpeakerUIDTag && !Preset.SpeakerUIDTag.IsNone())
	{
		if (const FNameProperty* NameProperty = CastField<FNameProperty>(Fields.SpeakerUIDTag))
		{
			NameProperty->SetPropertyValue(
				Fields.SpeakerUIDTag->ContainerPtrToValuePtr<void>(BranchMemory), Preset.SpeakerUIDTag);
		}
		else
		{
			FUMSEDialogueFieldMap::WriteTextLike(
				Fields.SpeakerUIDTag, BranchMemory, FText::FromName(Preset.SpeakerUIDTag));
		}
	}

	// --- Speaker data entry --------------------------------------------------
	if (Fields.SpeakerData && Fields.SpeakStruct && !Preset.GenderEntry.IsEmpty())
	{
		int64 GenderValue = 0;
		if (!FUMSEDialogueFieldMap::FindEnumValueByName(
			Fields.SpeakerData->KeyProp, Preset.GenderEntry, GenderValue))
		{
			UE_LOG(LogUMSEDialogueEditor, Warning,
				TEXT("Preset '%s' refers to gender '%s', which is not an entry on the Speaker Data key enum. "
					 "The branch was created without a speaker entry."),
				*Preset.Label, *Preset.GenderEntry);

			MarkDirty();
			return NewKey;
		}

		FScriptMapHelper Helper(Fields.SpeakerData,
			Fields.SpeakerData->ContainerPtrToValuePtr<void>(BranchMemory));

		// The struct default already carries one entry; replace it rather than adding
		// a second for the same speaker.
		Helper.EmptyValues();

		const int32 PairIndex = Helper.AddDefaultValue_Invalid_NeedsRehash();
		FUMSEDialogueFieldMap::WriteNumericAt(Fields.SpeakerData->KeyProp, Helper.GetKeyPtr(PairIndex), GenderValue);

		if (Fields.SpokenText && !Preset.SpokenText.IsEmpty())
		{
			FUMSEDialogueFieldMap::WriteTextLike(
				Fields.SpokenText, Helper.GetValuePtr(PairIndex), FText::FromString(Preset.SpokenText));
		}

		Helper.Rehash();
	}

	MarkDirty();
	return NewKey;
}

FUMSEBranchKey FUMSEDialogueDocument::DuplicateBranch(const FUMSEBranchKey& Source, const FVector2D& Position)
{
	const uint8* SourceMemory = GetBranchMemory(Source);
	if (!SourceMemory || !Fields.BranchStruct)
	{
		return FUMSEBranchKey();
	}

	TSharedPtr<FStructOnScope> NewBranch = MakeShared<FStructOnScope>(Fields.BranchStruct);
	Fields.BranchStruct->CopyScriptStruct(NewBranch->GetStructMemory(), SourceMemory);

	const int32 PreviousCount = Branches.Num();
	const FUMSEBranchKey NewKey(Branches.Add(NewBranch));
	RebuildOrderedKeys();

	DropLinksBeyond(PreviousCount);
	SetGraphPosition(NewKey, Position);

	MarkDirty();
	DocumentChangedEvent.Broadcast(EUMSEDialogueChange::BranchAdded, NewKey);

	return NewKey;
}

bool FUMSEDialogueDocument::RemoveBranch(const FUMSEBranchKey& Key)
{
	if (!Branches.IsValidIndex(Key.Index))
	{
		return false;
	}

	const int32 RemovedIndex = Key.Index;

	Branches.RemoveAt(RemovedIndex);
	RebuildOrderedKeys();

	// Branches are addressed positionally, so removing one shifts every later branch
	// down by one. Clear links that pointed at the removed branch and renumber links
	// that pointed past it - otherwise surviving replies would silently jump to a
	// different line of dialogue.
	RemapAllLinks([RemovedIndex](FUMSEBranchKey Target) -> FUMSEBranchKey
	{
		if (Target.Index == RemovedIndex)
		{
			return FUMSEBranchKey();
		}
		if (Target.Index > RemovedIndex)
		{
			return FUMSEBranchKey(Target.Index - 1);
		}
		return Target;
	});

	MarkDirty();
	DocumentChangedEvent.Broadcast(EUMSEDialogueChange::BranchRemoved, Key);

	return true;
}

int32 FUMSEDialogueDocument::AddReply(const FUMSEBranchKey& Key)
{
	uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.PlayerReplies)
	{
		return INDEX_NONE;
	}

	FScriptArrayHelper Helper(Fields.PlayerReplies, Fields.PlayerReplies->ContainerPtrToValuePtr<void>(Branch));
	const int32 NewIndex = Helper.AddValue();

	// AddValue leaves the element default-constructed; make sure it starts unlinked
	// rather than pointing at whatever index 0 happens to be.
	if (Fields.ReplyNextBranch)
	{
		WriteLink(Fields.ReplyNextBranch, Helper.GetElementPtr(NewIndex), FUMSEBranchKey());
	}

	// Adding the first reply to a branch that had no timeout removes its Continue
	// pin. Clear the stored target too, otherwise removing the reply later would
	// bring back a link the designer had already disconnected on screen.
	if (!HasFallthroughPin(Key))
	{
		ClearTimeoutTarget(Key);
	}

	MarkDirty();
	DocumentChangedEvent.Broadcast(EUMSEDialogueChange::BranchModified, Key);

	return NewIndex;
}

bool FUMSEDialogueDocument::RemoveReply(const FUMSEBranchKey& Key, int32 ReplyIndex)
{
	uint8* Branch = GetBranchMemory(Key);
	if (!Branch || !Fields.PlayerReplies || ReplyIndex < 0)
	{
		return false;
	}

	FScriptArrayHelper Helper(Fields.PlayerReplies, Fields.PlayerReplies->ContainerPtrToValuePtr<void>(Branch));
	if (!Helper.IsValidIndex(ReplyIndex))
	{
		return false;
	}

	Helper.RemoveValues(ReplyIndex, 1);

	// Removing a reply changes only this branch; the branch array itself is untouched.
	MarkDirty();
	DocumentChangedEvent.Broadcast(EUMSEDialogueChange::BranchModified, Key);

	return true;
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

void FUMSEDialogueDocument::Validate(TArray<FUMSEDialogueIssue>& OutIssues) const
{
	OutIssues.Reset();

	if (!Fields.bIsValid)
	{
		return;
	}

	const FUMSEBranchKey Entry = GetEntryKey();

	// --- Link topology ------------------------------------------------------
	// Resolved once and shared by the reachability walk and the inbound-link check, so
	// the two can never disagree about what counts as a link. Only links that resolve
	// are recorded: a target index the runtime's Array_IsValidIndex would reject is no
	// link at all, on screen or in play.

	const int32 BranchCount = Branches.Num();

	TArray<TArray<int32>> Successors;
	Successors.SetNum(BranchCount);

	TArray<int32> InboundLinks;
	InboundLinks.SetNumZeroed(BranchCount);

	for (const FUMSEBranchKey& Key : OrderedKeys)
	{
		TArray<int32>& Targets = Successors[Key.Index];

		const int32 ReplyCount = GetReplyCount(Key);
		for (int32 ReplyIndex = 0; ReplyIndex < ReplyCount; ++ReplyIndex)
		{
			FUMSEBranchKey Target;
			if (GetReplyTarget(Key, ReplyIndex, Target))
			{
				Targets.Add(Target.Index);
				++InboundLinks[Target.Index];
			}
		}

		FUMSEBranchKey TimeoutTarget;
		if (GetTimeoutTarget(Key, TimeoutTarget))
		{
			Targets.Add(TimeoutTarget.Index);
			++InboundLinks[TimeoutTarget.Index];
		}
	}

	// --- Reachability from the entry branch ---------------------------------

	TSet<FUMSEBranchKey> Reachable;
	{
		TArray<FUMSEBranchKey> Queue;
		if (Branches.IsValidIndex(Entry.Index))
		{
			Reachable.Add(Entry);
			Queue.Add(Entry);
		}

		for (int32 Cursor = 0; Cursor < Queue.Num(); ++Cursor)
		{
			for (const int32 TargetIndex : Successors[Queue[Cursor].Index])
			{
				const FUMSEBranchKey Target(TargetIndex);
				if (!Reachable.Contains(Target))
				{
					Reachable.Add(Target);
					Queue.Add(Target);
				}
			}
		}
	}

	TSet<FName> SeenBranchUIDs;

	for (const FUMSEBranchKey& Key : OrderedKeys)
	{
		// --- Duplicate branch UID -------------------------------------------
		const FName BranchUID = GetBranchUID(Key);
		if (!BranchUID.IsNone())
		{
			bool bAlreadySeen = false;
			SeenBranchUIDs.Add(BranchUID, &bAlreadySeen);
			if (bAlreadySeen)
			{
				OutIssues.Emplace(EUMSEDialogueIssueSeverity::Warning, Key,
					FText::Format(LOCTEXT("DuplicateBranchUID", "Branch UID '{0}' is used by more than one branch."),
						FText::FromName(BranchUID)));
			}
		}

		// --- The conversation never gets here -------------------------------
		// A branch earns its place by being reachable from the entry branch. A
		// connected In pin is not enough on its own: a branch wired back to itself,
		// or a knot of branches cut off from the start, has every pin filled in and
		// still never plays.
		//
		// The entry branch is the one exception - it is where the dialogue starts, so
		// it carries no In pin at all.
		//
		// Two errors rather than one, because the fix differs. Only the more specific
		// one is reported when both apply.
		const bool bIsEntry = (Key == Entry);
		const bool bHasInboundLink = InboundLinks[Key.Index] > 0;
		const bool bIsReachable = Reachable.Contains(Key);

		if (!bIsEntry && !bHasInboundLink)
		{
			OutIssues.Emplace(EUMSEDialogueIssueSeverity::Error, Key,
				LOCTEXT("NoInboundLink", "Nothing connects to this branch's In pin. Wire a reply, Continue or On Timeout output to it, or delete the branch."));
		}
		else if (!bIsEntry && !bIsReachable)
		{
			OutIssues.Emplace(EUMSEDialogueIssueSeverity::Error, Key,
				LOCTEXT("UnreachableFromEntry", "The dialogue can never reach this branch. Its In pin is connected, but only from branches that cannot be reached themselves - a branch wired back to itself, or a group cut off from the entry branch. Wire it in from the conversation, or delete it."));
		}

		// --- Reply links ----------------------------------------------------
		const int32 ReplyCount = GetReplyCount(Key);
		int32 LinkedReplies = 0;

		TSet<FName> SeenReplyUIDs;

		for (int32 ReplyIndex = 0; ReplyIndex < ReplyCount; ++ReplyIndex)
		{
			FUMSEBranchKey RawTarget;
			const bool bHasRaw = GetRawReplyTarget(Key, ReplyIndex, RawTarget);
			const bool bResolves = bHasRaw && Branches.IsValidIndex(RawTarget.Index);

			if (bResolves)
			{
				++LinkedReplies;
			}

			// An unresolved reply target is not a fault: the runtime's
			// Array_IsValidIndex check simply fails and the conversation ends there,
			// which is a normal way to finish a dialogue. Whether the index is -1 or
			// merely stale makes no difference at runtime, so neither is reported.

			if (Fields.ReplyText && GetReplyText(Key, ReplyIndex).IsEmpty())
			{
				OutIssues.Emplace(EUMSEDialogueIssueSeverity::Warning, Key,
					FText::Format(LOCTEXT("EmptyReplyText", "Reply {0} has no text."), FText::AsNumber(ReplyIndex + 1)),
					ReplyIndex);
			}

			// Duplicate reply UID within the same branch.
			if (Fields.ReplyUID)
			{
				if (const uint8* Reply = GetReplyMemory(Key, ReplyIndex))
				{
					if (const FNameProperty* NameProp = CastField<FNameProperty>(Fields.ReplyUID))
					{
						const FName ReplyUID = NameProp->GetPropertyValue(
							Fields.ReplyUID->ContainerPtrToValuePtr<void>(Reply));

						if (!ReplyUID.IsNone())
						{
							bool bAlreadySeen = false;
							SeenReplyUIDs.Add(ReplyUID, &bAlreadySeen);
							if (bAlreadySeen)
							{
								OutIssues.Emplace(EUMSEDialogueIssueSeverity::Warning, Key,
									FText::Format(LOCTEXT("DuplicateReplyUID", "Reply UID '{0}' appears more than once in this branch."),
										FText::FromName(ReplyUID)),
									ReplyIndex);
							}
						}
					}
				}
			}
		}

		// --- Timeout link ---------------------------------------------------
		FUMSEBranchKey TimeoutTarget;
		const bool bTimeoutResolves = GetTimeoutTarget(Key, TimeoutTarget);

		const bool bIsContinueBranch = IsContinueBranch(Key);

		// --- Dead end -------------------------------------------------------
		// Reported as info: ending the conversation is a legitimate authoring choice.
		if (LinkedReplies == 0 && !bTimeoutResolves)
		{
			OutIssues.Emplace(EUMSEDialogueIssueSeverity::Info, Key,
				bIsContinueBranch
					? LOCTEXT("DeadEndContinue", "This branch has no replies and no Continue target, so the dialogue ends here.")
					: LOCTEXT("DeadEnd", "This branch has no outgoing links, so the dialogue ends here."));
		}

		// --- Timing ---------------------------------------------------------
		if (Fields.SpeakerData && Fields.DialogueTime && Fields.SpokenAudio)
		{
			if (const uint8* Branch = GetBranchMemory(Key))
			{
				FScriptMapHelper Helper(Fields.SpeakerData, Fields.SpeakerData->ContainerPtrToValuePtr<void>(Branch));

				for (FScriptMapHelper::FIterator It = Helper.CreateIterator(); It; ++It)
				{
					const uint8* SpeakMemory = Helper.GetValuePtr(It);
					if (!SpeakMemory)
					{
						continue;
					}

					const double Time = FUMSEDialogueFieldMap::ReadReal(Fields.DialogueTime, SpeakMemory);

					bool bHasAudio = false;
					if (const FSoftObjectProperty* SoftProp = CastField<FSoftObjectProperty>(Fields.SpokenAudio))
					{
						const FSoftObjectPtr& Ptr = SoftProp->GetPropertyValue(
							Fields.SpokenAudio->ContainerPtrToValuePtr<void>(SpeakMemory));
						bHasAudio = !Ptr.IsNull();
					}
					else if (const FObjectPropertyBase* ObjectProp = CastField<FObjectPropertyBase>(Fields.SpokenAudio))
					{
						bHasAudio = ObjectProp->GetObjectPropertyValue(
							Fields.SpokenAudio->ContainerPtrToValuePtr<void>(SpeakMemory)) != nullptr;
					}

					if (!bHasAudio && Time <= 0.0)
					{
						OutIssues.Emplace(EUMSEDialogueIssueSeverity::Warning, Key,
							LOCTEXT("NoAudioNoTime", "A speaker entry has no audio and no positive Dialogue Time, so it may not advance."));
						break;
					}
				}
			}
		}
	}

	// Most severe first, so the panel leads with real errors.
	OutIssues.Sort([](const FUMSEDialogueIssue& A, const FUMSEDialogueIssue& B)
	{
		return static_cast<uint8>(A.Severity) > static_cast<uint8>(B.Severity);
	});
}

#undef LOCTEXT_NAMESPACE
