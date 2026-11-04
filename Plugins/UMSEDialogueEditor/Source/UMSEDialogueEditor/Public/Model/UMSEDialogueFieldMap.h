// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/UnrealType.h"

/**
 * Resolves every property the editor touches, by authored name, once per opened
 * dialogue.
 *
 * This is the layer that keeps the plugin free of any compile-time dependency on
 * UMSE: S_Dialogue_Branch and friends are Blueprint user structs, so they have no
 * C++ declaration to include. Everything is reached through FProperty pointers
 * captured here.
 *
 * Resolution is strict - a missing required field fails the open with a message
 * naming the field, rather than silently producing an empty graph.
 */
struct FUMSEDialogueFieldMap
{
	// --- Dialogue class -------------------------------------------------------

	/** The Branches TArray on the dialogue class. Branches are addressed by index. */
	FArrayProperty* BranchesProp = nullptr;

	/**
	 * Element struct of BranchesProp, i.e. S_Dialogue_Branch.
	 *
	 * TObjectPtr because the document reports it to the garbage collector, and
	 * FReferenceCollector::AddReferencedObject warns that passing a raw UObject*
	 * can crash under incremental GC.
	 */
	TObjectPtr<UScriptStruct> BranchStruct = nullptr;

	// --- Branch struct --------------------------------------------------------

	FProperty* BranchUID = nullptr;

	// Text-like fields are held as plain FProperty and read through ReadTextLike.
	// UMSE mixes FText, FString and FName for authored text, so constraining these to
	// FTextProperty silently loses fields.
	FProperty* SpeakerName = nullptr;

	FProperty* SpeakerUIDTag = nullptr;
	FMapProperty* SpeakerData = nullptr;
	FArrayProperty* PlayerReplies = nullptr;
	FStructProperty* ReplyTimeout = nullptr;
	FStructProperty* GraphPosition = nullptr;

	/** Components of GraphPosition, cached so node layout does not re-search per node. */
	FProperty* GraphPositionX = nullptr;
	FProperty* GraphPositionY = nullptr;

	// --- Reply struct ---------------------------------------------------------

	UScriptStruct* ReplyStruct = nullptr;
	FProperty* ReplyText = nullptr;
	FProperty* ReplyUID = nullptr;
	FProperty* ReplyNextBranch = nullptr;

	// --- Timeout struct -------------------------------------------------------

	UScriptStruct* TimeoutStruct = nullptr;
	FProperty* TimeoutNextBranch = nullptr;
	FProperty* TimeoutSeconds = nullptr;

	// --- Speak struct (value of SpeakerData) ----------------------------------

	UScriptStruct* SpeakStruct = nullptr;
	FProperty* SpokenText = nullptr;
	FProperty* SpokenAudio = nullptr;
	FProperty* DialogueTime = nullptr;

	/** True once Resolve has succeeded. */
	bool bIsValid = false;

	/**
	 * Resolve every property against the given dialogue class.
	 * @return false with OutError populated when a required field is absent.
	 */
	bool Resolve(UClass* DialogueClass, FText& OutError);

	// --- Generic property helpers --------------------------------------------

	/**
	 * Find a property on Struct whose authored name matches AuthoredName, ignoring
	 * case and whitespace.
	 *
	 * Blueprint user structs store properties as "<Name>_<Index>_<32 hex GUID>", so
	 * the authored name is consulted first (UStruct::GetAuthoredNameForField). The
	 * raw name with its GUID suffix stripped is used as a fallback, which covers
	 * native structs and any case where struct metadata is unavailable.
	 */
	static FProperty* FindPropertyByAuthoredName(UStruct* Struct, const FString& AuthoredName);

	/** Strips a trailing "_<digits>_<hex GUID>" from a Blueprint user-struct property name. */
	static FString StripGuidSuffix(const FString& PropertyName);

	/** Lowercases and removes whitespace/underscores so "Speaker Name" == "SpeakerName". */
	static FString NormalizeName(const FString& In);

	// Primary form: operates on a pointer to the value itself. Required for TMap keys
	// and TArray elements, where FScriptMapHelper/FScriptArrayHelper already resolved
	// the address and applying the property offset a second time would be wrong.

	/** Reads any integer-like property as int64. Returns 0 for non-numeric properties. */
	static int64 ReadNumericAt(const FProperty* Property, const void* ValuePtr);

	/** Writes int64 into any integer-like property. No-op for non-numeric properties. */
	static void WriteNumericAt(const FProperty* Property, void* ValuePtr, int64 Value);

	/** Reads any float/double property. */
	static double ReadRealAt(const FProperty* Property, const void* ValuePtr);

	/**
	 * Reads an FText, FString or FName property as display text.
	 *
	 * UMSE authors some fields as Text and others as String, so callers must not
	 * assume a single property class.
	 */
	static FText ReadTextLike(const FProperty* Property, const void* Container);

	/** True when Property is one of the text-like types ReadTextLike understands. */
	static bool IsTextLike(const FProperty* Property);

	/** Writes display text into an FText, FString or FName property. */
	static void WriteTextLike(const FProperty* Property, void* Container, const FText& Value);

	/**
	 * Resolves an enum entry by its authored display name, so presets can refer to
	 * "Male" rather than a magic number or "NewEnumerator0".
	 *
	 * @param EnumLikeProperty an FEnumProperty or enum-backed FByteProperty.
	 */
	static bool FindEnumValueByName(const FProperty* EnumLikeProperty, const FString& EntryName, int64& OutValue);

	// Convenience form: Container is the enclosing struct/object instance.

	static int64 ReadNumeric(const FProperty* Property, const void* Container);
	static void WriteNumeric(const FProperty* Property, void* Container, int64 Value);
	static double ReadReal(const FProperty* Property, const void* Container);
};
