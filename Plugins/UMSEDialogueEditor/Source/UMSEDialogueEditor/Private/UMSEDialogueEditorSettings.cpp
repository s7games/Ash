// Copyright Dreamrise Studios. All Rights Reserved.

#include "UMSEDialogueEditorSettings.h"

UUMSEDialogueEditorSettings::UUMSEDialogueEditorSettings()
{
	// Defaults match UMSE V1.54 as shipped.
	DialogueBaseClass = FSoftClassPath(TEXT("/Game/Dreamrise_UMSE/Blueprints/Dialogues/DialogueBase/BPO_DialogueBase.BPO_DialogueBase_C"));
	BranchesPropertyName = TEXT("Branches");

	// Populated by UMSE at runtime; nothing for a designer to author here.
	HiddenDialogueProperties = {
		TEXT("Owning Quest Manager"),
		TEXT("Executing Controller"),
		TEXT("Owning Actor"),
	};

	BranchUIDField       = TEXT("Branch UID");
	SpeakerNameField     = TEXT("Speaker Name");
	SpeakerUIDTagField   = TEXT("Speaker UID Tag");
	SpeakerDataField     = TEXT("Speaker Data");
	PlayerRepliesField   = TEXT("Player Replies");
	ReplyTimeoutField    = TEXT("ReplyTimeout");
	GraphPositionField   = TEXT("DialogueGraphPosition");

	ReplyTextField       = TEXT("Reply Text");
	ReplyUIDField        = TEXT("Reply UID");
	ReplyNextBranchField = TEXT("Next Branch Index");

	TimeoutNextBranchField = TEXT("Next Branch");
	TimeoutSecondsField    = TEXT("Dialogue Timeout");

	SpokenTextField  = TEXT("Spoken Text");
	SpokenAudioField = TEXT("Spoken Audio");
	DialogueTimeField = TEXT("Dialogue Time");

	EntryBranchKey = 0;
	AutoLayoutColumnWidth = 420;
	AutoLayoutRowHeight = 240;
	bAutoLayoutWhenPositionsUnset = true;

	// The two speaker roles every UMSE dialogue is built from.
	{
		FUMSEDialogueBranchPreset& NPC = BranchPresets.AddDefaulted_GetRef();
		NPC.Label = TEXT("NPC Dialogue Branch");
		NPC.SpeakerUIDTag = TEXT("[Owner]");
		NPC.GenderEntry = TEXT("Male");
		NPC.SpokenText = TEXT("Hello, I am NPC...");

		FUMSEDialogueBranchPreset& Player = BranchPresets.AddDefaulted_GetRef();
		Player.Label = TEXT("Player Dialogue Branch");
		Player.SpeakerUIDTag = TEXT("[Player]");
		Player.GenderEntry = TEXT("Male");
		Player.SpokenText = TEXT("Hello, I am Player...");
	}
}

const UUMSEDialogueEditorSettings& UUMSEDialogueEditorSettings::Get()
{
	const UUMSEDialogueEditorSettings* Settings = GetDefault<UUMSEDialogueEditorSettings>();
	check(Settings);
	return *Settings;
}
