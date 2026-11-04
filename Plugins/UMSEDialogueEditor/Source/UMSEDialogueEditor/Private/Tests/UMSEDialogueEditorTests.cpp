// Copyright Dreamrise Studios. All Rights Reserved.

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/Blueprint.h"
#include "Misc/AutomationTest.h"
#include "Model/UMSEDialogueDocument.h"
#include "Model/UMSEDialogueFieldMap.h"
#include "Modules/ModuleManager.h"
#include "UMSEDialogueEditorModule.h"
#include "UMSEDialogueEditorSettings.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UMSEDialogueTests
{
	// Deduced rather than spelled out, because the type changed under us: up to 5.4
	// EAutomationTestFlags is a struct wrapping a plain enum, so combining two values
	// yields int; from 5.7 it is a scoped enum class with ENUM_CLASS_FLAGS, so it
	// yields EAutomationTestFlags and int no longer converts. `auto` is right on both.
	static constexpr auto TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/**
	 * Every dialogue Blueprint in the project.
	 *
	 * Tests run against real UMSE content rather than fixtures, because the whole
	 * model layer is reflection over Blueprint user structs - a hand-built fixture
	 * would not exercise the part most likely to break.
	 */
	TArray<UBlueprint*> LoadAllDialogues()
	{
		FAssetRegistryModule& AssetRegistryModule =
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();
		AssetRegistry.SearchAllAssets(/*bSynchronousSearch*/ true);

		TSet<FTopLevelAssetPath> DialogueClassPaths;
		FUMSEDialogueEditorModule::GetDialogueClassPaths(DialogueClassPaths);

		FARFilter Filter;
		Filter.ClassPaths.Add(UBlueprint::StaticClass()->GetClassPathName());
		Filter.bRecursiveClasses = true;

		TArray<FAssetData> Assets;
		AssetRegistry.GetAssets(Filter, Assets);

		TArray<UBlueprint*> Dialogues;
		for (const FAssetData& AssetData : Assets)
		{
			if (FUMSEDialogueEditorModule::IsDialogueAsset(AssetData, DialogueClassPaths))
			{
				if (UBlueprint* Dialogue = Cast<UBlueprint>(AssetData.GetAsset()))
				{
					Dialogues.Add(Dialogue);
				}
			}
		}

		return Dialogues;
	}

	/** A dialogue with enough branches to exercise structural edits. */
	UBlueprint* FindDialogueWithBranches(int32 MinimumBranches)
	{
		for (UBlueprint* Dialogue : LoadAllDialogues())
		{
			FUMSEDialogueDocument Probe;
			FText Error;
			if (Probe.Load(Dialogue, Error) && Probe.GetBranchCount() >= MinimumBranches)
			{
				return Dialogue;
			}
		}
		return nullptr;
	}

	/** Snapshot of every outgoing link, keyed by branch index. */
	struct FLinkSnapshot
	{
		TMap<int32, TArray<int32>> ReplyTargets;
		TMap<int32, int32> TimeoutTargets;
	};

	FLinkSnapshot CaptureLinks(const FUMSEDialogueDocument& Document)
	{
		FLinkSnapshot Snapshot;

		for (const FUMSEBranchKey& Key : Document.GetOrderedKeys())
		{
			TArray<int32>& Targets = Snapshot.ReplyTargets.Add(Key.Index);

			const int32 ReplyCount = Document.GetReplyCount(Key);
			for (int32 ReplyIndex = 0; ReplyIndex < ReplyCount; ++ReplyIndex)
			{
				FUMSEBranchKey RawTarget;
				Document.GetRawReplyTarget(Key, ReplyIndex, RawTarget);
				Targets.Add(RawTarget.Index);
			}

			Snapshot.TimeoutTargets.Add(Key.Index, Document.GetRawTimeoutTargetIndex(Key));
		}

		return Snapshot;
	}
}

// ---------------------------------------------------------------------------
// Pure helpers - no assets required
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueNameHelperTest,
	"UMSE.DialogueEditor.Model.NameHelpers", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueNameHelperTest::RunTest(const FString& Parameters)
{
	using FMap = FUMSEDialogueFieldMap;

	// Blueprint user-struct properties carry "_<index>_<32 hex GUID>".
	TestEqual(TEXT("Strips a Blueprint GUID suffix"),
		FMap::StripGuidSuffix(TEXT("SpeakerName_26_9D7751354F694A556ED8DF93562B1E39")),
		FString(TEXT("SpeakerName")));

	TestEqual(TEXT("Keeps underscores that are part of the authored name"),
		FMap::StripGuidSuffix(TEXT("Player_Replies_10_FB7E054141ADA0AFB3509F92E568E5B6")),
		FString(TEXT("Player_Replies")));

	// Anything that is not exactly <digits>_<32 hex> must be left alone.
	TestEqual(TEXT("Leaves a plain name untouched"),
		FMap::StripGuidSuffix(TEXT("Branches")), FString(TEXT("Branches")));

	TestEqual(TEXT("Leaves a short trailing token untouched"),
		FMap::StripGuidSuffix(TEXT("Value_12_ABC")), FString(TEXT("Value_12_ABC")));

	TestEqual(TEXT("Leaves a non-hex 32-char suffix untouched"),
		FMap::StripGuidSuffix(TEXT("Value_12_ZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZ")),
		FString(TEXT("Value_12_ZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZZ")));

	// Matching must ignore case and whitespace so "Speaker Name" == "SpeakerName".
	TestEqual(TEXT("Normalises spacing and case"),
		FMap::NormalizeName(TEXT("Speaker Name")), FMap::NormalizeName(TEXT("speakername")));

	TestEqual(TEXT("Normalises underscores"),
		FMap::NormalizeName(TEXT("Next_Branch")), FMap::NormalizeName(TEXT("Next Branch")));

	TestNotEqual(TEXT("Distinct names stay distinct"),
		FMap::NormalizeName(TEXT("Next Branch")), FMap::NormalizeName(TEXT("Next Branch Index")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueBranchKeyTest,
	"UMSE.DialogueEditor.Model.BranchKey", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueBranchKeyTest::RunTest(const FString& Parameters)
{
	// 0 is a real branch; -1 is the "no link" state UMSE's Array_IsValidIndex rejects.
	TestTrue(TEXT("Zero is a set key"), FUMSEBranchKey(0).IsSet());
	TestFalse(TEXT("Default key is unset"), FUMSEBranchKey().IsSet());
	TestFalse(TEXT("Negative key is unset"), FUMSEBranchKey(-1).IsSet());

	TestEqual(TEXT("Default key is INDEX_NONE"), FUMSEBranchKey().Index, INDEX_NONE);
	TestTrue(TEXT("Equal keys compare equal"), FUMSEBranchKey(4) == FUMSEBranchKey(4));
	TestTrue(TEXT("Different keys compare unequal"), FUMSEBranchKey(4) != FUMSEBranchKey(5));

	return true;
}

// ---------------------------------------------------------------------------
// Reflection against real content
// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueFieldResolutionTest,
	"UMSE.DialogueEditor.Model.FieldResolution", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueFieldResolutionTest::RunTest(const FString& Parameters)
{
	const TArray<UBlueprint*> Dialogues = UMSEDialogueTests::LoadAllDialogues();
	if (Dialogues.Num() == 0)
	{
		AddWarning(TEXT("No dialogue Blueprints found; skipping."));
		return true;
	}

	for (UBlueprint* Dialogue : Dialogues)
	{
		FUMSEDialogueDocument Document;
		FText Error;

		if (!TestTrue(*FString::Printf(TEXT("'%s' opens"), *Dialogue->GetName()),
			Document.Load(Dialogue, Error)))
		{
			AddError(FString::Printf(TEXT("'%s': %s"), *Dialogue->GetName(), *Error.ToString()));
			continue;
		}

		const FUMSEDialogueFieldMap& Fields = Document.GetFields();

		// These four are what make the data a graph; the rest degrade gracefully.
		TestNotNull(TEXT("Branches array resolved"), Fields.BranchesProp);
		TestNotNull(TEXT("Branch struct resolved"), Fields.BranchStruct.Get());
		TestNotNull(TEXT("PlayerReplies resolved"), Fields.PlayerReplies);
		TestNotNull(TEXT("Reply NextBranch resolved"), Fields.ReplyNextBranch);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueLinkSemanticsTest,
	"UMSE.DialogueEditor.Model.LinkSemantics", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueLinkSemanticsTest::RunTest(const FString& Parameters)
{
	UBlueprint* Dialogue = UMSEDialogueTests::FindDialogueWithBranches(2);
	if (!Dialogue)
	{
		AddWarning(TEXT("No dialogue with 2+ branches; skipping."));
		return true;
	}

	FUMSEDialogueDocument Document;
	FText Error;
	if (!TestTrue(TEXT("Dialogue opens"), Document.Load(Dialogue, Error)))
	{
		return false;
	}

	const FUMSEBranchKey First(0);

	// A reply target resolves only when it addresses a real branch.
	const int32 ReplyCount = Document.GetReplyCount(First);
	if (ReplyCount > 0)
	{
		Document.SetReplyTarget(First, 0, FUMSEBranchKey(1));
		FUMSEBranchKey Resolved;
		TestTrue(TEXT("Valid index resolves"), Document.GetReplyTarget(First, 0, Resolved));
		TestEqual(TEXT("Resolved target matches"), Resolved.Index, 1);

		Document.SetReplyTarget(First, 0, FUMSEBranchKey(0));
		TestTrue(TEXT("Index 0 is a real link, not 'unset'"),
			Document.GetReplyTarget(First, 0, Resolved));
		TestEqual(TEXT("Resolved target is branch 0"), Resolved.Index, 0);

		Document.ClearReplyTarget(First, 0);
		TestFalse(TEXT("Cleared reply does not resolve"),
			Document.GetReplyTarget(First, 0, Resolved));

		Document.GetRawReplyTarget(First, 0, Resolved);
		TestEqual(TEXT("Clearing writes -1, which fails Array_IsValidIndex"),
			Resolved.Index, INDEX_NONE);

		Document.SetReplyTarget(First, 0, FUMSEBranchKey(9999));
		TestFalse(TEXT("Out-of-range index does not resolve"),
			Document.GetReplyTarget(First, 0, Resolved));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialoguePinRuleTest,
	"UMSE.DialogueEditor.Model.PinRules", UMSEDialogueTests::TestFlags)

bool FUMSEDialoguePinRuleTest::RunTest(const FString& Parameters)
{
	UBlueprint* Dialogue = UMSEDialogueTests::FindDialogueWithBranches(1);
	if (!Dialogue)
	{
		AddWarning(TEXT("No dialogues found; skipping."));
		return true;
	}

	FUMSEDialogueDocument Document;
	FText Error;
	if (!TestTrue(TEXT("Dialogue opens"), Document.Load(Dialogue, Error)))
	{
		return false;
	}

	// Work on a branch we can freely restructure.
	const FUMSEBranchKey Key = Document.AddBranch(FVector2D::ZeroVector);
	if (!TestTrue(TEXT("Scratch branch created"), Document.HasBranch(Key)))
	{
		return false;
	}

	const FUMSEDialogueFieldMap& Fields = Document.GetFields();
	if (!Fields.TimeoutSeconds || !Fields.ReplyTimeout)
	{
		AddWarning(TEXT("Timeout fields unavailable; skipping pin rules."));
		return true;
	}

	// Helper to set Reply Timeout directly, mirroring the details panel.
	auto SetTimeoutSeconds = [&Document, &Fields](const FUMSEBranchKey& Branch, double Seconds)
	{
		TSharedPtr<FStructOnScope> BranchStruct = Document.GetBranchStruct(Branch);
		check(BranchStruct.IsValid());

		void* TimeoutMemory = Fields.ReplyTimeout->ContainerPtrToValuePtr<void>(BranchStruct->GetStructMemory());
		if (const FNumericProperty* Numeric = CastField<FNumericProperty>(Fields.TimeoutSeconds))
		{
			Numeric->SetFloatingPointPropertyValue(
				Fields.TimeoutSeconds->ContainerPtrToValuePtr<void>(TimeoutMemory), Seconds);
		}
	};

	// No replies, no timeout -> Continue.
	SetTimeoutSeconds(Key, -1.0);
	TestEqual(TEXT("No replies, timeout -1: reply count is zero"), Document.GetReplyCount(Key), 0);
	TestFalse(TEXT("No replies, timeout -1: has no timeout"), Document.HasTimeout(Key));
	TestTrue(TEXT("No replies, timeout -1: is a Continue branch"), Document.IsContinueBranch(Key));
	TestTrue(TEXT("No replies, timeout -1: has a pin"), Document.HasFallthroughPin(Key));

	// Zero counts as a timeout: it fires immediately.
	SetTimeoutSeconds(Key, 0.0);
	TestTrue(TEXT("Timeout 0 counts as a timeout"), Document.HasTimeout(Key));
	TestFalse(TEXT("Timeout 0 is not a Continue branch"), Document.IsContinueBranch(Key));
	TestTrue(TEXT("Timeout 0 has a pin"), Document.HasFallthroughPin(Key));

	// Replies with a timeout -> On Timeout pin.
	SetTimeoutSeconds(Key, 5.0);
	Document.AddReply(Key);
	TestTrue(TEXT("Replies + timeout: has a pin"), Document.HasFallthroughPin(Key));
	TestFalse(TEXT("Replies + timeout: not a Continue branch"), Document.IsContinueBranch(Key));

	// Replies without a timeout -> no pin at all.
	SetTimeoutSeconds(Key, -1.0);
	TestFalse(TEXT("Replies + no timeout: has no pin"), Document.HasFallthroughPin(Key));
	TestFalse(TEXT("Replies + no timeout: not a Continue branch"), Document.IsContinueBranch(Key));

	FUMSEBranchKey Unused;
	TestFalse(TEXT("Replies + no timeout: reports no fall-through link"),
		Document.GetTimeoutTarget(Key, Unused));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueAddReplyClearsContinueTest,
	"UMSE.DialogueEditor.Model.AddReplyClearsContinue", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueAddReplyClearsContinueTest::RunTest(const FString& Parameters)
{
	UBlueprint* Dialogue = UMSEDialogueTests::FindDialogueWithBranches(1);
	if (!Dialogue)
	{
		AddWarning(TEXT("No dialogues found; skipping."));
		return true;
	}

	FUMSEDialogueDocument Document;
	FText Error;
	if (!TestTrue(TEXT("Dialogue opens"), Document.Load(Dialogue, Error)))
	{
		return false;
	}

	const FUMSEBranchKey Key = Document.AddBranch(FVector2D::ZeroVector);

	// Wire the Continue pin somewhere real.
	Document.SetTimeoutTarget(Key, FUMSEBranchKey(0));
	TestEqual(TEXT("Continue target stored"), Document.GetRawTimeoutTargetIndex(Key), 0);

	// Adding a reply removes the Continue pin, so the stale target must be cleared -
	// otherwise removing the reply would resurrect a link the designer never made.
	Document.AddReply(Key);
	TestFalse(TEXT("Pin is gone once a reply exists without a timeout"),
		Document.HasFallthroughPin(Key));
	TestEqual(TEXT("Continue target was cleared to -1"),
		Document.GetRawTimeoutTargetIndex(Key), INDEX_NONE);

	// Removing the reply brings the pin back, unconnected.
	Document.RemoveReply(Key, 0);
	TestTrue(TEXT("Pin returns when the reply is removed"), Document.HasFallthroughPin(Key));

	FUMSEBranchKey Resolved;
	TestFalse(TEXT("Returned pin is not silently reconnected"),
		Document.GetTimeoutTarget(Key, Resolved));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueRemoveBranchRemapTest,
	"UMSE.DialogueEditor.Model.RemoveBranchRemapsLinks", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueRemoveBranchRemapTest::RunTest(const FString& Parameters)
{
	UBlueprint* Dialogue = UMSEDialogueTests::FindDialogueWithBranches(4);
	if (!Dialogue)
	{
		AddWarning(TEXT("No dialogue with 4+ branches; skipping."));
		return true;
	}

	FUMSEDialogueDocument Document;
	FText Error;
	if (!TestTrue(TEXT("Dialogue opens"), Document.Load(Dialogue, Error)))
	{
		return false;
	}

	const int32 CountBefore = Document.GetBranchCount();
	const UMSEDialogueTests::FLinkSnapshot Before = UMSEDialogueTests::CaptureLinks(Document);

	// Remove from the middle so there are branches on both sides of the shift.
	const int32 RemovedIndex = 1;
	if (!TestTrue(TEXT("Branch removed"), Document.RemoveBranch(FUMSEBranchKey(RemovedIndex))))
	{
		return false;
	}

	TestEqual(TEXT("Branch count drops by one"), Document.GetBranchCount(), CountBefore - 1);

	const UMSEDialogueTests::FLinkSnapshot After = UMSEDialogueTests::CaptureLinks(Document);

	// Every surviving branch must have moved down by one if it was after the removal,
	// and every link must have been remapped the same way.
	auto ExpectedTarget = [RemovedIndex](int32 OldTarget) -> int32
	{
		if (OldTarget == RemovedIndex)
		{
			return INDEX_NONE; // pointed at the deleted branch
		}
		if (OldTarget > RemovedIndex)
		{
			return OldTarget - 1; // shifted down
		}
		return OldTarget; // unaffected
	};

	for (int32 OldIndex = 0; OldIndex < CountBefore; ++OldIndex)
	{
		if (OldIndex == RemovedIndex)
		{
			continue;
		}

		const int32 NewIndex = (OldIndex > RemovedIndex) ? OldIndex - 1 : OldIndex;

		const TArray<int32>* OldTargets = Before.ReplyTargets.Find(OldIndex);
		const TArray<int32>* NewTargets = After.ReplyTargets.Find(NewIndex);

		if (!OldTargets || !NewTargets)
		{
			AddError(FString::Printf(TEXT("Missing snapshot for branch %d -> %d"), OldIndex, NewIndex));
			continue;
		}

		if (!TestEqual(
			*FString::Printf(TEXT("Branch %d keeps its reply count"), OldIndex),
			NewTargets->Num(), OldTargets->Num()))
		{
			continue;
		}

		for (int32 ReplyIndex = 0; ReplyIndex < OldTargets->Num(); ++ReplyIndex)
		{
			const int32 Old = (*OldTargets)[ReplyIndex];
			const int32 Expected = ExpectedTarget(Old);

			// Targets that were already dangling are left as they were.
			if (Old < 0 || Old >= CountBefore)
			{
				continue;
			}

			TestEqual(
				*FString::Printf(TEXT("Branch %d reply %d remapped from %d"), OldIndex, ReplyIndex, Old),
				(*NewTargets)[ReplyIndex], Expected);
		}

		const int32* OldTimeout = Before.TimeoutTargets.Find(OldIndex);
		const int32* NewTimeout = After.TimeoutTargets.Find(NewIndex);
		if (OldTimeout && NewTimeout && *OldTimeout >= 0 && *OldTimeout < CountBefore)
		{
			TestEqual(
				*FString::Printf(TEXT("Branch %d timeout remapped from %d"), OldIndex, *OldTimeout),
				*NewTimeout, ExpectedTarget(*OldTimeout));
		}
	}

	// Nothing may still point at, or past, the end of the array.
	for (const FUMSEBranchKey& Key : Document.GetOrderedKeys())
	{
		const int32 ReplyCount = Document.GetReplyCount(Key);
		for (int32 ReplyIndex = 0; ReplyIndex < ReplyCount; ++ReplyIndex)
		{
			FUMSEBranchKey Raw;
			Document.GetRawReplyTarget(Key, ReplyIndex, Raw);
			TestTrue(
				*FString::Printf(TEXT("Branch %d reply %d is in range or unset"), Key.Index, ReplyIndex),
				Raw.Index == INDEX_NONE || Document.HasBranch(Raw));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueRoundTripTest,
	"UMSE.DialogueEditor.Model.RoundTrip", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueRoundTripTest::RunTest(const FString& Parameters)
{
	const TArray<UBlueprint*> Dialogues = UMSEDialogueTests::LoadAllDialogues();
	if (Dialogues.Num() == 0)
	{
		AddWarning(TEXT("No dialogue Blueprints found; skipping."));
		return true;
	}

	for (UBlueprint* Dialogue : Dialogues)
	{
		FUMSEDialogueDocument Document;
		FText Error;

		if (!Document.Load(Dialogue, Error) || Document.GetBranchCount() == 0)
		{
			continue;
		}

		const UMSEDialogueTests::FLinkSnapshot Before = UMSEDialogueTests::CaptureLinks(Document);
		const int32 CountBefore = Document.GetBranchCount();

		// Writes the same values back, so the asset is unchanged. Nothing is compiled
		// and nothing is written to disk.
		FText SaveError;
		if (!TestTrue(*FString::Printf(TEXT("'%s' writes back"), *Dialogue->GetName()),
			Document.Save(SaveError, /*bCompile*/ false, /*bSavePackage*/ false)))
		{
			AddError(SaveError.ToString());
			continue;
		}

		FUMSEDialogueDocument Reloaded;
		if (!TestTrue(*FString::Printf(TEXT("'%s' reloads"), *Dialogue->GetName()),
			Reloaded.Load(Dialogue, Error)))
		{
			continue;
		}

		TestEqual(*FString::Printf(TEXT("'%s' keeps its branch count"), *Dialogue->GetName()),
			Reloaded.GetBranchCount(), CountBefore);

		const UMSEDialogueTests::FLinkSnapshot After = UMSEDialogueTests::CaptureLinks(Reloaded);

		for (const TPair<int32, TArray<int32>>& Pair : Before.ReplyTargets)
		{
			const TArray<int32>* AfterTargets = After.ReplyTargets.Find(Pair.Key);
			if (!TestNotNull(
				*FString::Printf(TEXT("'%s' branch %d survives"), *Dialogue->GetName(), Pair.Key),
				AfterTargets))
			{
				continue;
			}

			TestEqual(
				*FString::Printf(TEXT("'%s' branch %d keeps its reply targets"), *Dialogue->GetName(), Pair.Key),
				*AfterTargets, Pair.Value);
		}

		for (const TPair<int32, int32>& Pair : Before.TimeoutTargets)
		{
			if (const int32* AfterTimeout = After.TimeoutTargets.Find(Pair.Key))
			{
				TestEqual(
					*FString::Printf(TEXT("'%s' branch %d keeps its timeout target"), *Dialogue->GetName(), Pair.Key),
					*AfterTimeout, Pair.Value);
			}
		}

		// Node positions live inside the branch data, so they must survive too.
		for (const FUMSEBranchKey& Key : Document.GetOrderedKeys())
		{
			TestTrue(
				*FString::Printf(TEXT("'%s' branch %d keeps its position"), *Dialogue->GetName(), Key.Index),
				Document.GetGraphPosition(Key).Equals(Reloaded.GetGraphPosition(Key), 0.01));
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueAddBranchTest,
	"UMSE.DialogueEditor.Model.AddBranch", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueAddBranchTest::RunTest(const FString& Parameters)
{
	UBlueprint* Dialogue = UMSEDialogueTests::FindDialogueWithBranches(1);
	if (!Dialogue)
	{
		AddWarning(TEXT("No dialogues found; skipping."));
		return true;
	}

	FUMSEDialogueDocument Document;
	FText Error;
	if (!TestTrue(TEXT("Dialogue opens"), Document.Load(Dialogue, Error)))
	{
		return false;
	}

	const int32 CountBefore = Document.GetBranchCount();
	const FVector2D Position(321.0, -654.0);

	const FUMSEBranchKey NewKey = Document.AddBranch(Position);

	TestEqual(TEXT("Branch count grows by one"), Document.GetBranchCount(), CountBefore + 1);
	TestEqual(TEXT("New branch is appended"), NewKey.Index, CountBefore);
	TestTrue(TEXT("New branch exists"), Document.HasBranch(NewKey));
	TestTrue(TEXT("Requested position is stored"),
		Document.GetGraphPosition(NewKey).Equals(Position, 0.01));
	TestEqual(TEXT("New branch has no replies"), Document.GetReplyCount(NewKey), 0);

	// The struct default is NextBranch=0, which would silently point at the entry
	// branch; a new branch must start unconnected.
	FUMSEBranchKey Resolved;
	TestFalse(TEXT("New branch starts unconnected"), Document.GetTimeoutTarget(NewKey, Resolved));
	TestEqual(TEXT("New branch stores -1, not the struct default of 0"),
		Document.GetRawTimeoutTargetIndex(NewKey), INDEX_NONE);

	// Duplicating must copy content but not alias it.
	const FUMSEBranchKey CopyKey = Document.DuplicateBranch(NewKey, FVector2D(10.0, 20.0));
	TestTrue(TEXT("Duplicate exists"), Document.HasBranch(CopyKey));
	TestNotEqual(TEXT("Duplicate is a distinct branch"), CopyKey.Index, NewKey.Index);
	TestNotEqual(TEXT("Duplicate has its own memory"),
		(void*)Document.GetBranchStruct(CopyKey).Get(),
		(void*)Document.GetBranchStruct(NewKey).Get());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueBranchPresetTest,
	"UMSE.DialogueEditor.Model.BranchPresets", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueBranchPresetTest::RunTest(const FString& Parameters)
{
	UBlueprint* Dialogue = UMSEDialogueTests::FindDialogueWithBranches(1);
	if (!Dialogue)
	{
		AddWarning(TEXT("No dialogues found; skipping."));
		return true;
	}

	FUMSEDialogueDocument Document;
	FText Error;
	if (!TestTrue(TEXT("Dialogue opens"), Document.Load(Dialogue, Error)))
	{
		return false;
	}

	const TArray<FUMSEDialogueBranchPreset>& Presets = UUMSEDialogueEditorSettings::Get().BranchPresets;
	if (!TestTrue(TEXT("Presets are configured"), Presets.Num() >= 2))
	{
		return false;
	}

	for (const FUMSEDialogueBranchPreset& Preset : Presets)
	{
		const FUMSEBranchKey Key = Document.AddBranchFromPreset(FVector2D::ZeroVector, Preset);
		if (!TestTrue(*FString::Printf(TEXT("Preset '%s' created a branch"), *Preset.Label),
			Document.HasBranch(Key)))
		{
			continue;
		}

		TestEqual(*FString::Printf(TEXT("Preset '%s' sets the speaker tag"), *Preset.Label),
			Document.GetSpeakerUIDTag(Key), Preset.SpeakerUIDTag);

		// Exactly one speaker entry: the struct default must have been replaced, not
		// added alongside.
		TestEqual(*FString::Printf(TEXT("Preset '%s' authors a single speaker entry"), *Preset.Label),
			Document.GetSpeakerDataCount(Key), 1);

		TestEqual(*FString::Printf(TEXT("Preset '%s' writes its placeholder line"), *Preset.Label),
			Document.GetPreviewSpokenText(Key).ToString(), Preset.SpokenText);

		// A preset branch is still a fresh branch: no replies, nothing wired.
		TestEqual(*FString::Printf(TEXT("Preset '%s' starts with no replies"), *Preset.Label),
			Document.GetReplyCount(Key), 0);

		FUMSEBranchKey Resolved;
		TestFalse(*FString::Printf(TEXT("Preset '%s' starts unconnected"), *Preset.Label),
			Document.GetTimeoutTarget(Key, Resolved));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueAutoLayoutTest,
	"UMSE.DialogueEditor.Model.AutoLayout", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueAutoLayoutTest::RunTest(const FString& Parameters)
{
	UBlueprint* Dialogue = UMSEDialogueTests::FindDialogueWithBranches(3);
	if (!Dialogue)
	{
		AddWarning(TEXT("No dialogue with 3+ branches; skipping."));
		return true;
	}

	FUMSEDialogueDocument Document;
	FText Error;
	if (!TestTrue(TEXT("Dialogue opens"), Document.Load(Dialogue, Error)))
	{
		return false;
	}

	Document.AutoLayout();

	// Auto-layout must place every branch somewhere unique, or nodes would stack.
	TSet<FString> SeenPositions;
	for (const FUMSEBranchKey& Key : Document.GetOrderedKeys())
	{
		const FVector2D Position = Document.GetGraphPosition(Key);
		const FString Signature = FString::Printf(TEXT("%.0f,%.0f"), Position.X, Position.Y);

		TestFalse(
			*FString::Printf(TEXT("Branch %d does not overlap another"), Key.Index),
			SeenPositions.Contains(Signature));

		SeenPositions.Add(Signature);
	}

	TestFalse(TEXT("Layout is no longer all at the origin"), Document.AreAllPositionsUnset());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueValidationTest,
	"UMSE.DialogueEditor.Model.Validation", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueValidationTest::RunTest(const FString& Parameters)
{
	UBlueprint* Dialogue = UMSEDialogueTests::FindDialogueWithBranches(2);
	if (!Dialogue)
	{
		AddWarning(TEXT("No dialogue with 2+ branches; skipping."));
		return true;
	}

	FUMSEDialogueDocument Document;
	FText Error;
	if (!TestTrue(TEXT("Dialogue opens"), Document.Load(Dialogue, Error)))
	{
		return false;
	}

	// An unconnected or stale link is a normal way to end a dialogue - the runtime's
	// Array_IsValidIndex check fails and the conversation stops - so it must not be
	// reported as a problem, only noted as an ending.
	const FUMSEBranchKey Key = Document.AddBranch(FVector2D::ZeroVector);
	const int32 ReplyIndex = Document.AddReply(Key);
	if (ReplyIndex == INDEX_NONE)
	{
		AddWarning(TEXT("Could not add a reply; skipping."));
		return true;
	}

	// Count problems before and after breaking the link, so unrelated findings on the
	// same branch (an empty reply, say) do not confuse the result.
	auto CountProblems = [&Document, &Key]() -> int32
	{
		TArray<FUMSEDialogueIssue> Found;
		Document.Validate(Found);

		int32 Count = 0;
		for (const FUMSEDialogueIssue& Issue : Found)
		{
			if (Issue.Branch == Key && Issue.Severity != EUMSEDialogueIssueSeverity::Info)
			{
				++Count;
			}
		}
		return Count;
	};

	const int32 ProblemsBefore = CountProblems();

	Document.SetReplyTarget(Key, ReplyIndex, FUMSEBranchKey(9999));

	TestEqual(TEXT("Making a reply target unresolvable adds no new problem"),
		CountProblems(), ProblemsBefore);

	TArray<FUMSEDialogueIssue> Issues;
	Document.Validate(Issues);

	const bool bReportedAsEnding = Issues.ContainsByPredicate(
		[&Key](const FUMSEDialogueIssue& Issue)
		{
			return Issue.Branch == Key
				&& Issue.Severity == EUMSEDialogueIssueSeverity::Info;
		});

	TestTrue(TEXT("A branch with no resolving links is noted as an ending"), bReportedAsEnding);

	// Issues are ordered most severe first so the panel leads with real problems.
	for (int32 Index = 1; Index < Issues.Num(); ++Index)
	{
		TestTrue(TEXT("Issues are sorted by descending severity"),
			static_cast<uint8>(Issues[Index - 1].Severity) >= static_cast<uint8>(Issues[Index].Severity));
	}

	// Validation must never report an out-of-range branch key.
	for (const FUMSEDialogueIssue& Issue : Issues)
	{
		TestTrue(TEXT("Reported branch exists"), Document.HasBranch(Issue.Branch));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueStaleLinkTest,
	"UMSE.DialogueEditor.Model.StaleLinksDoNotResurrect", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueStaleLinkTest::RunTest(const FString& Parameters)
{
	UBlueprint* Dialogue = UMSEDialogueTests::FindDialogueWithBranches(1);
	if (!Dialogue)
	{
		AddWarning(TEXT("No dialogues found; skipping."));
		return true;
	}

	FUMSEDialogueDocument Document;
	FText Error;
	if (!TestTrue(TEXT("Dialogue opens"), Document.Load(Dialogue, Error)))
	{
		return false;
	}

	const FUMSEBranchKey First(0);
	const int32 CountBefore = Document.GetBranchCount();

	// Real UMSE content carries these: a target index left behind by an edit, pointing
	// past the end of the array. The runtime's Array_IsValidIndex rejects it, so today
	// it means "no link" - and it has to keep meaning that after the array grows.
	// Read back raw throughout: whether the branch currently shows a Continue pin is a
	// separate rule, and what is under test here is the stored index itself.
	Document.SetTimeoutTarget(First, FUMSEBranchKey(CountBefore + 1));

	if (!TestEqual(TEXT("The stale target is out of range to begin with"),
		Document.GetRawTimeoutTargetIndex(First), CountBefore + 1))
	{
		return false;
	}

	// Appending enough branches makes that index address something real again.
	const FUMSEBranchKey Added = Document.AddBranch(FVector2D::ZeroVector);
	const FUMSEBranchKey Resurrected = Document.AddBranch(FVector2D::ZeroVector);

	if (!TestTrue(TEXT("Scratch branches created"),
		Document.HasBranch(Added) && Document.HasBranch(Resurrected)))
	{
		return false;
	}

	TestEqual(TEXT("A dead target is cleared rather than becoming a live wire"),
		Document.GetRawTimeoutTargetIndex(First), INDEX_NONE);

	// The other side: links that were already valid must be left exactly as they were.
	Document.SetTimeoutTarget(First, Added);
	Document.AddBranch(FVector2D::ZeroVector);

	TestEqual(TEXT("A live link survives a later append, pointing where it did"),
		Document.GetRawTimeoutTargetIndex(First), Added.Index);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueUnconnectedInputTest,
	"UMSE.DialogueEditor.Model.UnconnectedInputIsError", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueUnconnectedInputTest::RunTest(const FString& Parameters)
{
	UBlueprint* Dialogue = UMSEDialogueTests::FindDialogueWithBranches(1);
	if (!Dialogue)
	{
		AddWarning(TEXT("No dialogues found; skipping."));
		return true;
	}

	FUMSEDialogueDocument Document;
	FText Error;
	if (!TestTrue(TEXT("Dialogue opens"), Document.Load(Dialogue, Error)))
	{
		return false;
	}

	auto HasErrorOn = [&Document](const FUMSEBranchKey& Branch) -> bool
	{
		TArray<FUMSEDialogueIssue> Issues;
		Document.Validate(Issues);

		return Issues.ContainsByPredicate([&Branch](const FUMSEDialogueIssue& Issue)
		{
			return Issue.Branch == Branch && Issue.Severity == EUMSEDialogueIssueSeverity::Error;
		});
	};

	// Two fresh branches: neither is wired to anything, so both have an empty In pin.
	const FUMSEBranchKey Target = Document.AddBranch(FVector2D::ZeroVector);
	const FUMSEBranchKey Source = Document.AddBranch(FVector2D::ZeroVector);

	if (!TestTrue(TEXT("Scratch branches created"),
		Document.HasBranch(Target) && Document.HasBranch(Source)))
	{
		return false;
	}

	// 1. Nothing leads here at all.
	TestTrue(TEXT("A branch nothing leads to is an error"), HasErrorOn(Target));

	// 2. Fed only by a branch that is itself unreachable. The In pin is connected and
	//    the conversation still never arrives, so this stays an error.
	//    A fresh branch has no replies and no timeout, so its second pin is a Continue.
	if (!TestTrue(TEXT("Source branch has a Continue pin"), Document.HasFallthroughPin(Source)))
	{
		return false;
	}

	Document.SetTimeoutTarget(Source, Target);

	FUMSEBranchKey Resolved;
	if (!TestTrue(TEXT("Continue link resolves"), Document.GetTimeoutTarget(Source, Resolved))
		|| !TestEqual(TEXT("Continue link lands on the target"), Resolved.Index, Target.Index))
	{
		return false;
	}

	TestTrue(TEXT("A link from an unreachable branch is still an error"), HasErrorOn(Target));
	TestTrue(TEXT("The branch feeding it is unconnected itself"), HasErrorOn(Source));

	// 3. Wired to itself. Every pin is filled in; the branch still never plays.
	Document.ClearTimeoutTarget(Source);
	Document.SetTimeoutTarget(Target, Target);
	TestTrue(TEXT("A branch wired only to itself is an error"), HasErrorOn(Target));

	// 4. Reached from the entry branch, which is reachable by definition. A reply is
	//    added rather than reusing whatever the sample asset happens to have, so the
	//    test does not depend on how that dialogue was authored.
	Document.ClearTimeoutTarget(Target);

	const FUMSEBranchKey Entry = Document.GetEntryKey();
	if (!TestTrue(TEXT("Entry branch exists"), Document.HasBranch(Entry)))
	{
		return false;
	}

	const int32 EntryReply = Document.AddReply(Entry);
	if (!TestTrue(TEXT("Reply added to the entry branch"), EntryReply != INDEX_NONE))
	{
		return false;
	}

	Document.SetReplyTarget(Entry, EntryReply, Target);

	if (!TestTrue(TEXT("Entry link resolves"), Document.GetReplyTarget(Entry, EntryReply, Resolved))
		|| !TestEqual(TEXT("Entry link lands on the target"), Resolved.Index, Target.Index))
	{
		return false;
	}

	TestFalse(TEXT("Being reached from the entry branch clears the error"), HasErrorOn(Target));

	// A link that does not resolve is no link: it must not satisfy the rule.
	Document.SetReplyTarget(Entry, EntryReply, FUMSEBranchKey(9999));
	TestTrue(TEXT("A dangling link does not count as reaching it"), HasErrorOn(Target));

	// The entry branch carries no In pin at all, so it can never be reported.
	TestFalse(TEXT("The entry branch is never reported"), HasErrorOn(Entry));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUMSEDialogueLinkNotificationTest,
	"UMSE.DialogueEditor.Model.LinkNotifications", UMSEDialogueTests::TestFlags)

bool FUMSEDialogueLinkNotificationTest::RunTest(const FString& Parameters)
{
	UBlueprint* Dialogue = UMSEDialogueTests::FindDialogueWithBranches(1);
	if (!Dialogue)
	{
		AddWarning(TEXT("No dialogues found; skipping."));
		return true;
	}

	FUMSEDialogueDocument Document;
	FText Error;
	if (!TestTrue(TEXT("Dialogue opens"), Document.Load(Dialogue, Error)))
	{
		return false;
	}

	const FUMSEBranchKey Target = Document.AddBranch(FVector2D::ZeroVector);
	const FUMSEBranchKey Source = Document.AddBranch(FVector2D::ZeroVector);

	int32 LinkNotifications = 0;
	const FDelegateHandle Handle = Document.OnDocumentChanged().AddLambda(
		[&LinkNotifications](EUMSEDialogueChange Change, FUMSEBranchKey)
		{
			if (Change == EUMSEDialogueChange::LinksChanged)
			{
				++LinkNotifications;
			}
		});

	Document.SetTimeoutTarget(Source, Target);
	TestEqual(TEXT("Making a link notifies once"), LinkNotifications, 1);

	// Breaking links in bulk re-writes plenty of pins that were already clear. Those
	// must not dirty the asset or re-run validation.
	Document.SetTimeoutTarget(Source, Target);
	TestEqual(TEXT("Re-writing the same link notifies nothing"), LinkNotifications, 1);

	Document.ClearTimeoutTarget(Source);
	TestEqual(TEXT("Breaking a link notifies once"), LinkNotifications, 2);

	Document.ClearTimeoutTarget(Source);
	TestEqual(TEXT("Clearing an already-clear link notifies nothing"), LinkNotifications, 2);

	// The lambda captures a local, so it must not outlive this frame.
	Document.OnDocumentChanged().Remove(Handle);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
