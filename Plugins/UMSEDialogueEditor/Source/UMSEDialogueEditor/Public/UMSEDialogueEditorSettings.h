// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPath.h"
#include "UMSEDialogueEditorSettings.generated.h"

/**
 * A "Add <something> Dialogue Branch" entry in the graph's right-click menu.
 *
 * Presets exist so the common branch shapes come pre-filled instead of being typed
 * out every time. They are data rather than code, so a project can add its own
 * speaker roles without touching the plugin.
 */
USTRUCT()
struct FUMSEDialogueBranchPreset
{
	GENERATED_BODY()

	/** Shown in the graph context menu as "Add <Label>". */
	UPROPERTY(config, EditAnywhere, Category = "Preset")
	FString Label;

	/** Written to the branch's Speaker UID Tag, e.g. [Owner] or [Player]. */
	UPROPERTY(config, EditAnywhere, Category = "Preset")
	FName SpeakerUIDTag;

	/**
	 * Which Speaker Data entry to create, by the gender enum's display name -
	 * "Male", "Female", "Metahuman" in stock UMSE. Left blank, no entry is added.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Preset")
	FString GenderEntry;

	/** Placeholder line written into that entry's Spoken Text. */
	UPROPERTY(config, EditAnywhere, Category = "Preset")
	FString SpokenText;
};

/**
 * Project Settings -> Plugins -> UMSE Dialogue Editor.
 *
 * Every name the plugin looks up is configurable. Nothing about UMSE's data model
 * is hardcoded in C++, so renaming a struct field in the Blueprint editor is fixed
 * here rather than by recompiling the plugin.
 *
 * Field names are matched against the struct's *authored* name
 * (UStruct::GetAuthoredNameForField), because Blueprint user-struct properties carry
 * a GUID suffix on disk - e.g. "SpeakerName_26_9D7751354F694A556ED8DF93562B1E39".
 * Matching is whitespace- and case-insensitive, so "Speaker Name" and "SpeakerName"
 * are equivalent.
 */
UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "UMSE Dialogue Editor"))
class UMSEDIALOGUEEDITOR_API UUMSEDialogueEditorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UUMSEDialogueEditorSettings();

	//~ Begin UDeveloperSettings
	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
	//~ End UDeveloperSettings

	static const UUMSEDialogueEditorSettings& Get();

	/**
	 * Base class a Blueprint must derive from for the "Edit Dialogue Graph" action to
	 * appear on it. Defaults to UMSE's BPO_DialogueBase.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Dialogue Class", meta = (MetaClass = "/Script/CoreUObject.Object"))
	FSoftClassPath DialogueBaseClass;

	/** Name of the array property on the dialogue class holding every branch. */
	UPROPERTY(config, EditAnywhere, Category = "Dialogue Class")
	FString BranchesPropertyName;

	/**
	 * Dialogue variables hidden from the Dialogue Properties panel.
	 *
	 * Defaults to the references UMSE fills in at runtime, which are not authoring
	 * data and only add noise. Matched by authored name, whitespace- and
	 * case-insensitively.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Dialogue Class")
	TArray<FString> HiddenDialogueProperties;

	// ---------------------------------------------------------------------------
	// Branch struct (S_Dialogue_Branch)
	// ---------------------------------------------------------------------------

	UPROPERTY(config, EditAnywhere, Category = "Branch Fields")
	FString BranchUIDField;

	UPROPERTY(config, EditAnywhere, Category = "Branch Fields")
	FString SpeakerNameField;

	UPROPERTY(config, EditAnywhere, Category = "Branch Fields")
	FString SpeakerUIDTagField;

	UPROPERTY(config, EditAnywhere, Category = "Branch Fields")
	FString SpeakerDataField;

	UPROPERTY(config, EditAnywhere, Category = "Branch Fields")
	FString PlayerRepliesField;

	UPROPERTY(config, EditAnywhere, Category = "Branch Fields")
	FString ReplyTimeoutField;

	/** Vector2D holding the node's position on the graph canvas. */
	UPROPERTY(config, EditAnywhere, Category = "Branch Fields")
	FString GraphPositionField;

	// ---------------------------------------------------------------------------
	// Reply struct (S_UMDS_DialogueReply)
	// ---------------------------------------------------------------------------

	UPROPERTY(config, EditAnywhere, Category = "Reply Fields")
	FString ReplyTextField;

	UPROPERTY(config, EditAnywhere, Category = "Reply Fields")
	FString ReplyUIDField;

	/** Branch this reply jumps to. Type must match the Branches map key type. */
	UPROPERTY(config, EditAnywhere, Category = "Reply Fields")
	FString ReplyNextBranchField;

	// ---------------------------------------------------------------------------
	// Timeout struct (S_UMDS_DialogueTimeout)
	// ---------------------------------------------------------------------------

	UPROPERTY(config, EditAnywhere, Category = "Timeout Fields")
	FString TimeoutNextBranchField;

	UPROPERTY(config, EditAnywhere, Category = "Timeout Fields")
	FString TimeoutSecondsField;

	// ---------------------------------------------------------------------------
	// Speak struct (S_UMDS_DialogueSpeak)
	// ---------------------------------------------------------------------------

	UPROPERTY(config, EditAnywhere, Category = "Speak Fields")
	FString SpokenTextField;

	UPROPERTY(config, EditAnywhere, Category = "Speak Fields")
	FString SpokenAudioField;

	UPROPERTY(config, EditAnywhere, Category = "Speak Fields")
	FString DialogueTimeField;

	// ---------------------------------------------------------------------------
	// Graph behaviour
	// ---------------------------------------------------------------------------

	/**
	 * Numeric key treated as the dialogue's entry point. Used to seed auto-layout and
	 * the reachability check. Ignored when the Branches map is keyed by FName, in
	 * which case the first authored branch is used.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Graph")
	int64 EntryBranchKey;

	/** Horizontal spacing between auto-layout columns, in graph units. */
	UPROPERTY(config, EditAnywhere, Category = "Graph", meta = (ClampMin = "120", UIMin = "120", UIMax = "1200"))
	int32 AutoLayoutColumnWidth;

	/** Vertical spacing between auto-layout rows, in graph units. */
	UPROPERTY(config, EditAnywhere, Category = "Graph", meta = (ClampMin = "80", UIMin = "80", UIMax = "800"))
	int32 AutoLayoutRowHeight;

	/**
	 * Run auto-layout when an opened dialogue has every node sitting at the origin.
	 * All stock UMSE dialogues ship this way, since DialogueGraphPosition was never
	 * populated - without this they would all load stacked on top of each other.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Graph")
	bool bAutoLayoutWhenPositionsUnset;

	/** Pre-filled branch types offered in the graph's right-click menu. */
	UPROPERTY(config, EditAnywhere, Category = "Graph")
	TArray<FUMSEDialogueBranchPreset> BranchPresets;
};
