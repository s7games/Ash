// Copyright Dreamrise Studios. All Rights Reserved.

#include "UMSEValidateDialoguesCommandlet.h"

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/Blueprint.h"
#include "Model/UMSEDialogueDocument.h"
#include "Modules/ModuleManager.h"
#include "UMSEDialogueEditorLog.h"
#include "UMSEDialogueEditorModule.h"
#include "UMSEDialogueEditorSettings.h"

namespace UMSEValidateDialoguesPrivate
{
	/**
	 * Compact description of everything the editor round-trips, used to prove that
	 * writing branches back to the CDO and reading them again is lossless.
	 */
	FString MakeSignature(const FUMSEDialogueDocument& Document)
	{
		FString Signature;

		for (const FUMSEBranchKey& Key : Document.GetOrderedKeys())
		{
			FUMSEBranchKey TimeoutTarget;
			const bool bTimeout = Document.GetTimeoutTarget(Key, TimeoutTarget);

			Signature += FString::Printf(TEXT("B%s|uid=%s|spk=%s|txt=%s|to=%s|pos=%s|"),
				*Key.ToString(),
				*Document.GetBranchUID(Key).ToString(),
				*Document.GetSpeakerName(Key).ToString(),
				*Document.GetPreviewSpokenText(Key).ToString(),
				bTimeout ? *TimeoutTarget.ToString() : TEXT("-"),
				*Document.GetGraphPosition(Key).ToString());

			const int32 ReplyCount = Document.GetReplyCount(Key);
			for (int32 ReplyIndex = 0; ReplyIndex < ReplyCount; ++ReplyIndex)
			{
				FUMSEBranchKey Target;
				const bool bLinked = Document.GetReplyTarget(Key, ReplyIndex, Target);

				Signature += FString::Printf(TEXT("R%d->%s='%s';"),
					ReplyIndex,
					bLinked ? *Target.ToString() : TEXT("-"),
					*Document.GetReplyText(Key, ReplyIndex).ToString());
			}

			Signature += TEXT("\n");
		}

		return Signature;
	}
}

UUMSEValidateDialoguesCommandlet::UUMSEValidateDialoguesCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UUMSEValidateDialoguesCommandlet::Main(const FString& Params)
{
	TArray<FString> Tokens;
	TArray<FString> Switches;
	ParseCommandLine(*Params, Tokens, Switches);

	const bool bVerbose = Switches.Contains(TEXT("Verbose"));
	const bool bTestRoundTrip = Switches.Contains(TEXT("TestRoundTrip"));

	if (bTestRoundTrip)
	{
		UE_LOG(LogUMSEDialogueEditor, Display,
			TEXT("Round-trip test enabled: branches will be written to the in-memory CDO and re-read. Nothing is compiled and no packages are saved."));
	}

	int32 RoundTripFailures = 0;

	FAssetRegistryModule& AssetRegistryModule =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();

	UE_LOG(LogUMSEDialogueEditor, Display, TEXT("Scanning asset registry..."));
	AssetRegistry.SearchAllAssets(/*bSynchronousSearch*/ true);

	TSet<FTopLevelAssetPath> DialogueClassPaths;
	FUMSEDialogueEditorModule::GetDialogueClassPaths(DialogueClassPaths);

	if (DialogueClassPaths.Num() == 0)
	{
		UE_LOG(LogUMSEDialogueEditor, Error,
			TEXT("Could not resolve the dialogue base class '%s'. Check Project Settings -> Plugins -> UMSE Dialogue Editor."),
			*UUMSEDialogueEditorSettings::Get().DialogueBaseClass.ToString());
		return 1;
	}

	UE_LOG(LogUMSEDialogueEditor, Display, TEXT("Dialogue classes known to the registry: %d"), DialogueClassPaths.Num());

	FARFilter Filter;
	Filter.ClassPaths.Add(UBlueprint::StaticClass()->GetClassPathName());
	Filter.bRecursiveClasses = true;

	TArray<FAssetData> BlueprintAssets;
	AssetRegistry.GetAssets(Filter, BlueprintAssets);

	int32 DialogueCount = 0;
	int32 FailedToOpen = 0;
	int32 TotalBranches = 0;
	int32 ErrorIssues = 0;
	int32 WarningIssues = 0;
	int32 InfoIssues = 0;

	for (const FAssetData& AssetData : BlueprintAssets)
	{
		if (!FUMSEDialogueEditorModule::IsDialogueAsset(AssetData, DialogueClassPaths))
		{
			continue;
		}

		UBlueprint* DialogueBlueprint = Cast<UBlueprint>(AssetData.GetAsset());
		if (!DialogueBlueprint)
		{
			continue;
		}

		++DialogueCount;

		FUMSEDialogueDocument Document;
		FText LoadError;

		if (!Document.Load(DialogueBlueprint, LoadError))
		{
			++FailedToOpen;
			UE_LOG(LogUMSEDialogueEditor, Error, TEXT("[%s] could not be opened: %s"),
				*DialogueBlueprint->GetName(), *LoadError.ToString());
			continue;
		}

		const FUMSEDialogueFieldMap& Fields = Document.GetFields();
		TotalBranches += Document.GetBranchCount();

		UE_LOG(LogUMSEDialogueEditor, Display,
			TEXT("[%s] %d branches, container '%s', branch struct '%s', entry '%s'"),
			*DialogueBlueprint->GetName(),
			Document.GetBranchCount(),
			Fields.BranchesProp ? *Fields.BranchesProp->GetClass()->GetName() : TEXT("?"),
			Fields.BranchStruct ? *Fields.BranchStruct->GetName() : TEXT("?"),
			*Document.GetEntryKey().ToString());

		if (bVerbose)
		{
			for (const FUMSEBranchKey& Key : Document.GetOrderedKeys())
			{
				FUMSEBranchKey TimeoutTarget;
				const bool bTimeoutResolves = Document.GetTimeoutTarget(Key, TimeoutTarget);

				UE_LOG(LogUMSEDialogueEditor, Display,
					TEXT("    branch %s  speaker='%s'  uid='%s'  replies=%d  timeout->%s (raw=%d, secs=%.2f)  pos=%s"),
					*Key.ToString(),
					*Document.GetSpeakerName(Key).ToString(),
					*Document.GetBranchUID(Key).ToString(),
					Document.GetReplyCount(Key),
					bTimeoutResolves ? *TimeoutTarget.ToString() : TEXT("(none)"),
					Document.GetRawTimeoutTargetIndex(Key),
					Document.GetTimeoutSeconds(Key),
					*Document.GetGraphPosition(Key).ToString());

				const int32 ReplyCount = Document.GetReplyCount(Key);
				for (int32 ReplyIndex = 0; ReplyIndex < ReplyCount; ++ReplyIndex)
				{
					FUMSEBranchKey Target;
					const bool bResolved = Document.GetReplyTarget(Key, ReplyIndex, Target);

					UE_LOG(LogUMSEDialogueEditor, Display, TEXT("        reply %d -> %s  '%s'"),
						ReplyIndex,
						bResolved ? *Target.ToString() : TEXT("(none)"),
						*Document.GetReplyText(Key, ReplyIndex).ToString());
				}
			}
		}

		if (bTestRoundTrip && Document.GetBranchCount() > 0)
		{
			const FString Before = UMSEValidateDialoguesPrivate::MakeSignature(Document);

			FText SaveError;
			if (!Document.Save(SaveError, /*bCompile*/ false, /*bSavePackage*/ false))
			{
				++RoundTripFailures;
				UE_LOG(LogUMSEDialogueEditor, Error, TEXT("[%s] round-trip save failed: %s"),
					*DialogueBlueprint->GetName(), *SaveError.ToString());
			}
			else
			{
				FUMSEDialogueDocument Reloaded;
				FText ReloadError;

				if (!Reloaded.Load(DialogueBlueprint, ReloadError))
				{
					++RoundTripFailures;
					UE_LOG(LogUMSEDialogueEditor, Error, TEXT("[%s] round-trip reload failed: %s"),
						*DialogueBlueprint->GetName(), *ReloadError.ToString());
				}
				else
				{
					const FString After = UMSEValidateDialoguesPrivate::MakeSignature(Reloaded);
					if (Before != After)
					{
						++RoundTripFailures;
						UE_LOG(LogUMSEDialogueEditor, Error,
							TEXT("[%s] round-trip MISMATCH\n--- before ---\n%s\n--- after ---\n%s"),
							*DialogueBlueprint->GetName(), *Before, *After);
					}
					else
					{
						UE_LOG(LogUMSEDialogueEditor, Display,
							TEXT("    round-trip OK (%d branches preserved exactly)"), Reloaded.GetBranchCount());
					}
				}
			}
		}

		TArray<FUMSEDialogueIssue> Issues;
		Document.Validate(Issues);

		for (const FUMSEDialogueIssue& Issue : Issues)
		{
			switch (Issue.Severity)
			{
			case EUMSEDialogueIssueSeverity::Error:
				++ErrorIssues;
				UE_LOG(LogUMSEDialogueEditor, Error, TEXT("    [%s] branch %s: %s"),
					*DialogueBlueprint->GetName(), *Issue.Branch.ToString(), *Issue.Message.ToString());
				break;

			case EUMSEDialogueIssueSeverity::Warning:
				++WarningIssues;
				UE_LOG(LogUMSEDialogueEditor, Warning, TEXT("    [%s] branch %s: %s"),
					*DialogueBlueprint->GetName(), *Issue.Branch.ToString(), *Issue.Message.ToString());
				break;

			default:
				++InfoIssues;
				if (bVerbose)
				{
					UE_LOG(LogUMSEDialogueEditor, Display, TEXT("    [%s] branch %s: %s"),
						*DialogueBlueprint->GetName(), *Issue.Branch.ToString(), *Issue.Message.ToString());
				}
				break;
			}
		}
	}

	UE_LOG(LogUMSEDialogueEditor, Display, TEXT("=========================================="));
	UE_LOG(LogUMSEDialogueEditor, Display, TEXT("Dialogues found      : %d"), DialogueCount);
	UE_LOG(LogUMSEDialogueEditor, Display, TEXT("Failed to open       : %d"), FailedToOpen);
	UE_LOG(LogUMSEDialogueEditor, Display, TEXT("Total branches       : %d"), TotalBranches);
	UE_LOG(LogUMSEDialogueEditor, Display, TEXT("Errors / Warnings    : %d / %d (%d info)"), ErrorIssues, WarningIssues, InfoIssues);
	if (bTestRoundTrip)
	{
		UE_LOG(LogUMSEDialogueEditor, Display, TEXT("Round-trip failures  : %d"), RoundTripFailures);
	}
	UE_LOG(LogUMSEDialogueEditor, Display, TEXT("=========================================="));

	// Only a hard failure gates CI. Warnings cover cases the event graph may legally
	// handle, so failing on them would flag stock UMSE content.
	return (ErrorIssues > 0 || FailedToOpen > 0 || RoundTripFailures > 0) ? 1 : 0;
}
