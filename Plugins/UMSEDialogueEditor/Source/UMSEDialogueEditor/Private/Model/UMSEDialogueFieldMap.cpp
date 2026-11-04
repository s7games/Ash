// Copyright Dreamrise Studios. All Rights Reserved.

#include "Model/UMSEDialogueFieldMap.h"

#include "UMSEDialogueEditorLog.h"
#include "UMSEDialogueEditorSettings.h"
#include "UObject/TextProperty.h"

#define LOCTEXT_NAMESPACE "UMSEDialogueFieldMap"

namespace UMSEDialogueFieldMapPrivate
{
	/** True when Char is a lowercase or uppercase hex digit. */
	FORCEINLINE bool IsHexDigit(TCHAR Char)
	{
		return (Char >= TEXT('0') && Char <= TEXT('9'))
			|| (Char >= TEXT('a') && Char <= TEXT('f'))
			|| (Char >= TEXT('A') && Char <= TEXT('F'));
	}

	FText MakeMissingFieldError(const FString& FieldName, const UStruct* Owner)
	{
		return FText::Format(
			LOCTEXT("MissingField", "Could not find a property named '{0}' on '{1}'.\n\nIf UMSE renamed this field, update it under Project Settings -> Plugins -> UMSE Dialogue Editor."),
			FText::FromString(FieldName),
			FText::FromString(Owner ? Owner->GetName() : TEXT("<null>")));
	}
}

FString FUMSEDialogueFieldMap::NormalizeName(const FString& In)
{
	FString Out;
	Out.Reserve(In.Len());
	for (const TCHAR Char : In)
	{
		if (Char == TEXT(' ') || Char == TEXT('_') || Char == TEXT('\t'))
		{
			continue;
		}
		Out.AppendChar(FChar::ToLower(Char));
	}
	return Out;
}

FString FUMSEDialogueFieldMap::StripGuidSuffix(const FString& PropertyName)
{
	// Blueprint user-struct properties are stored as "<Authored>_<Index>_<32 hex>".
	// Walk back from the end so authored names containing underscores survive.
	int32 LastUnderscore = INDEX_NONE;
	if (!PropertyName.FindLastChar(TEXT('_'), LastUnderscore) || LastUnderscore <= 0)
	{
		return PropertyName;
	}

	const int32 GuidLen = PropertyName.Len() - LastUnderscore - 1;
	if (GuidLen != 32)
	{
		return PropertyName;
	}

	for (int32 Index = LastUnderscore + 1; Index < PropertyName.Len(); ++Index)
	{
		if (!UMSEDialogueFieldMapPrivate::IsHexDigit(PropertyName[Index]))
		{
			return PropertyName;
		}
	}

	// Drop the GUID, then drop the numeric index that precedes it.
	FString WithoutGuid = PropertyName.Left(LastUnderscore);

	int32 IndexUnderscore = INDEX_NONE;
	if (WithoutGuid.FindLastChar(TEXT('_'), IndexUnderscore) && IndexUnderscore > 0)
	{
		bool bAllDigits = IndexUnderscore + 1 < WithoutGuid.Len();
		for (int32 Index = IndexUnderscore + 1; Index < WithoutGuid.Len(); ++Index)
		{
			if (!FChar::IsDigit(WithoutGuid[Index]))
			{
				bAllDigits = false;
				break;
			}
		}

		if (bAllDigits)
		{
			WithoutGuid = WithoutGuid.Left(IndexUnderscore);
		}
	}

	return WithoutGuid;
}

FProperty* FUMSEDialogueFieldMap::FindPropertyByAuthoredName(UStruct* Struct, const FString& AuthoredName)
{
	if (!Struct || AuthoredName.IsEmpty())
	{
		return nullptr;
	}

	const FString Wanted = NormalizeName(AuthoredName);

	// Pass 1: the struct's own authored name. This is the reliable path for
	// Blueprint user structs, where it returns the friendly name the designer typed.
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		FProperty* Property = *It;
		const FString Authored = Struct->GetAuthoredNameForField(Property);
		if (!Authored.IsEmpty() && NormalizeName(Authored) == Wanted)
		{
			return Property;
		}
	}

	// Pass 2: raw property name with any Blueprint GUID suffix removed. Covers
	// native structs and any case where the user-struct metadata is unavailable.
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		FProperty* Property = *It;
		if (NormalizeName(StripGuidSuffix(Property->GetName())) == Wanted)
		{
			return Property;
		}
	}

	return nullptr;
}

int64 FUMSEDialogueFieldMap::ReadNumericAt(const FProperty* Property, const void* ValuePtr)
{
	if (!Property || !ValuePtr)
	{
		return 0;
	}

	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
	{
		return EnumProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(ValuePtr);
	}
	if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property))
	{
		return NumericProperty->IsFloatingPoint()
			? static_cast<int64>(NumericProperty->GetFloatingPointPropertyValue(ValuePtr))
			: NumericProperty->GetSignedIntPropertyValue(ValuePtr);
	}
	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
	{
		return BoolProperty->GetPropertyValue(ValuePtr) ? 1 : 0;
	}

	return 0;
}

void FUMSEDialogueFieldMap::WriteNumericAt(const FProperty* Property, void* ValuePtr, int64 Value)
{
	if (!Property || !ValuePtr)
	{
		return;
	}

	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
	{
		EnumProperty->GetUnderlyingProperty()->SetIntPropertyValue(ValuePtr, Value);
		return;
	}
	if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property))
	{
		if (NumericProperty->IsFloatingPoint())
		{
			NumericProperty->SetFloatingPointPropertyValue(ValuePtr, static_cast<double>(Value));
		}
		else
		{
			NumericProperty->SetIntPropertyValue(ValuePtr, Value);
		}
		return;
	}
	if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
	{
		BoolProperty->SetPropertyValue(ValuePtr, Value != 0);
	}
}

double FUMSEDialogueFieldMap::ReadRealAt(const FProperty* Property, const void* ValuePtr)
{
	if (!Property || !ValuePtr)
	{
		return 0.0;
	}

	if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property))
	{
		return NumericProperty->IsFloatingPoint()
			? NumericProperty->GetFloatingPointPropertyValue(ValuePtr)
			: static_cast<double>(NumericProperty->GetSignedIntPropertyValue(ValuePtr));
	}

	return 0.0;
}

bool FUMSEDialogueFieldMap::IsTextLike(const FProperty* Property)
{
	return Property
		&& (CastField<FTextProperty>(Property) != nullptr
			|| CastField<FStrProperty>(Property) != nullptr
			|| CastField<FNameProperty>(Property) != nullptr);
}

FText FUMSEDialogueFieldMap::ReadTextLike(const FProperty* Property, const void* Container)
{
	if (!Property || !Container)
	{
		return FText::GetEmpty();
	}

	const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Container);

	if (const FTextProperty* TextProperty = CastField<FTextProperty>(Property))
	{
		return TextProperty->GetPropertyValue(ValuePtr);
	}
	if (const FStrProperty* StrProperty = CastField<FStrProperty>(Property))
	{
		return FText::FromString(StrProperty->GetPropertyValue(ValuePtr));
	}
	if (const FNameProperty* NameProperty = CastField<FNameProperty>(Property))
	{
		const FName Value = NameProperty->GetPropertyValue(ValuePtr);
		return Value.IsNone() ? FText::GetEmpty() : FText::FromName(Value);
	}

	return FText::GetEmpty();
}

void FUMSEDialogueFieldMap::WriteTextLike(const FProperty* Property, void* Container, const FText& Value)
{
	if (!Property || !Container)
	{
		return;
	}

	void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Container);

	if (const FTextProperty* TextProperty = CastField<FTextProperty>(Property))
	{
		TextProperty->SetPropertyValue(ValuePtr, Value);
	}
	else if (const FStrProperty* StrProperty = CastField<FStrProperty>(Property))
	{
		StrProperty->SetPropertyValue(ValuePtr, Value.ToString());
	}
	else if (const FNameProperty* NameProperty = CastField<FNameProperty>(Property))
	{
		NameProperty->SetPropertyValue(ValuePtr, FName(*Value.ToString()));
	}
}

bool FUMSEDialogueFieldMap::FindEnumValueByName(const FProperty* EnumLikeProperty, const FString& EntryName, int64& OutValue)
{
	if (!EnumLikeProperty || EntryName.IsEmpty())
	{
		return false;
	}

	const UEnum* Enum = nullptr;
	if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(EnumLikeProperty))
	{
		Enum = EnumProperty->GetEnum();
	}
	else if (const FByteProperty* ByteProperty = CastField<FByteProperty>(EnumLikeProperty))
	{
		Enum = ByteProperty->Enum;
	}

	if (!Enum)
	{
		return false;
	}

	const FString Wanted = NormalizeName(EntryName);

	for (int32 Index = 0; Index < Enum->NumEnums(); ++Index)
	{
		// Skip the implicit _MAX sentinel.
		const FString RawName = Enum->GetNameStringByIndex(Index);
		if (RawName.EndsWith(TEXT("_MAX")))
		{
			continue;
		}

		// Blueprint enums store designer-facing names as display names; the raw name
		// stays "NewEnumeratorN", so both are worth checking.
		if (NormalizeName(Enum->GetDisplayNameTextByIndex(Index).ToString()) == Wanted
			|| NormalizeName(RawName) == Wanted)
		{
			OutValue = Enum->GetValueByIndex(Index);
			return true;
		}
	}

	return false;
}

int64 FUMSEDialogueFieldMap::ReadNumeric(const FProperty* Property, const void* Container)
{
	return (Property && Container)
		? ReadNumericAt(Property, Property->ContainerPtrToValuePtr<void>(Container))
		: 0;
}

void FUMSEDialogueFieldMap::WriteNumeric(const FProperty* Property, void* Container, int64 Value)
{
	if (Property && Container)
	{
		WriteNumericAt(Property, Property->ContainerPtrToValuePtr<void>(Container), Value);
	}
}

double FUMSEDialogueFieldMap::ReadReal(const FProperty* Property, const void* Container)
{
	return (Property && Container)
		? ReadRealAt(Property, Property->ContainerPtrToValuePtr<void>(Container))
		: 0.0;
}

bool FUMSEDialogueFieldMap::Resolve(UClass* DialogueClass, FText& OutError)
{
	using namespace UMSEDialogueFieldMapPrivate;

	*this = FUMSEDialogueFieldMap();

	if (!DialogueClass)
	{
		OutError = LOCTEXT("NoClass", "No dialogue class supplied.");
		return false;
	}

	const UUMSEDialogueEditorSettings& Settings = UUMSEDialogueEditorSettings::Get();

	// --- Branches array ------------------------------------------------------

	BranchesProp = CastField<FArrayProperty>(FindPropertyByAuthoredName(DialogueClass, Settings.BranchesPropertyName));
	if (!BranchesProp)
	{
		// Enumerate what is actually there; a wrong field name is by far the most
		// likely reason to land here and guessing wastes the user's time.
		UE_LOG(LogUMSEDialogueEditor, Error,
			TEXT("Could not resolve '%s' on '%s'. Properties present on this class:"),
			*Settings.BranchesPropertyName, *DialogueClass->GetName());

		for (TFieldIterator<FProperty> It(DialogueClass); It; ++It)
		{
			FProperty* Property = *It;
			UE_LOG(LogUMSEDialogueEditor, Error, TEXT("    %-52s  authored='%s'  type=%s"),
				*Property->GetName(),
				*DialogueClass->GetAuthoredNameForField(Property),
				*Property->GetClass()->GetName());
		}

		OutError = MakeMissingFieldError(Settings.BranchesPropertyName, DialogueClass);
		return false;
	}

	FStructProperty* BranchElementProp = CastField<FStructProperty>(BranchesProp->Inner);
	if (!BranchElementProp || !BranchElementProp->Struct)
	{
		OutError = FText::Format(
			LOCTEXT("BranchesNotStruct", "'{0}' is not an array of structs."),
			FText::FromString(Settings.BranchesPropertyName));
		return false;
	}
	BranchStruct = BranchElementProp->Struct;

	// --- Player replies (required: this is what makes the data a graph) ------

	PlayerReplies = CastField<FArrayProperty>(FindPropertyByAuthoredName(BranchStruct, Settings.PlayerRepliesField));
	if (!PlayerReplies)
	{
		OutError = MakeMissingFieldError(Settings.PlayerRepliesField, BranchStruct);
		return false;
	}

	FStructProperty* ReplyInner = CastField<FStructProperty>(PlayerReplies->Inner);
	if (!ReplyInner || !ReplyInner->Struct)
	{
		OutError = FText::Format(
			LOCTEXT("RepliesNotStruct", "'{0}' is not an array of structs."),
			FText::FromString(Settings.PlayerRepliesField));
		return false;
	}
	ReplyStruct = ReplyInner->Struct;

	ReplyNextBranch = FindPropertyByAuthoredName(ReplyStruct, Settings.ReplyNextBranchField);
	if (!ReplyNextBranch)
	{
		OutError = MakeMissingFieldError(Settings.ReplyNextBranchField, ReplyStruct);
		return false;
	}

	// --- Optional branch fields ---------------------------------------------
	// Absence degrades presentation only, so warn and carry on rather than
	// refusing to open a dialogue the designer still needs to edit.

	BranchUID     = FindPropertyByAuthoredName(BranchStruct, Settings.BranchUIDField);
	SpeakerName   = FindPropertyByAuthoredName(BranchStruct, Settings.SpeakerNameField);
	SpeakerUIDTag = FindPropertyByAuthoredName(BranchStruct, Settings.SpeakerUIDTagField);
	SpeakerData   = CastField<FMapProperty>(FindPropertyByAuthoredName(BranchStruct, Settings.SpeakerDataField));
	ReplyTimeout  = CastField<FStructProperty>(FindPropertyByAuthoredName(BranchStruct, Settings.ReplyTimeoutField));
	GraphPosition = CastField<FStructProperty>(FindPropertyByAuthoredName(BranchStruct, Settings.GraphPositionField));

	ReplyText = FindPropertyByAuthoredName(ReplyStruct, Settings.ReplyTextField);
	ReplyUID  = FindPropertyByAuthoredName(ReplyStruct, Settings.ReplyUIDField);

	if (ReplyTimeout && ReplyTimeout->Struct)
	{
		TimeoutStruct = ReplyTimeout->Struct;
		TimeoutNextBranch = FindPropertyByAuthoredName(TimeoutStruct, Settings.TimeoutNextBranchField);
		TimeoutSeconds = FindPropertyByAuthoredName(TimeoutStruct, Settings.TimeoutSecondsField);
	}

	if (SpeakerData)
	{
		if (FStructProperty* SpeakValueProp = CastField<FStructProperty>(SpeakerData->ValueProp))
		{
			SpeakStruct = SpeakValueProp->Struct;
			SpokenText   = FindPropertyByAuthoredName(SpeakStruct, Settings.SpokenTextField);
			SpokenAudio  = FindPropertyByAuthoredName(SpeakStruct, Settings.SpokenAudioField);
			DialogueTime = FindPropertyByAuthoredName(SpeakStruct, Settings.DialogueTimeField);
		}
	}

	// The graph position must be a two-component vector for layout to round-trip.
	// Components are resolved generically rather than casting to FVector2D, so this
	// works whether the struct stores floats or LWC doubles.
	if (GraphPosition)
	{
		GraphPositionX = FindPropertyByAuthoredName(GraphPosition->Struct, TEXT("X"));
		GraphPositionY = FindPropertyByAuthoredName(GraphPosition->Struct, TEXT("Y"));

		if (!GraphPositionX || !GraphPositionY)
		{
			UE_LOG(LogUMSEDialogueEditor, Warning,
				TEXT("'%s' is not a vector type; node positions will not be saved."),
				*Settings.GraphPositionField);
			GraphPosition = nullptr;
			GraphPositionX = nullptr;
			GraphPositionY = nullptr;
		}
	}

	// One consolidated warning rather than a wall of separate lines.
	auto WarnIfMissing = [](const void* Resolved, const FString& FieldName)
	{
		if (!Resolved)
		{
			UE_LOG(LogUMSEDialogueEditor, Warning,
				TEXT("Optional field '%s' was not found; the editor will run without it."), *FieldName);
		}
	};

	WarnIfMissing(BranchUID, Settings.BranchUIDField);
	WarnIfMissing(SpeakerName, Settings.SpeakerNameField);
	WarnIfMissing(SpeakerData, Settings.SpeakerDataField);
	WarnIfMissing(ReplyText, Settings.ReplyTextField);
	WarnIfMissing(ReplyTimeout, Settings.ReplyTimeoutField);
	WarnIfMissing(GraphPosition, Settings.GraphPositionField);

	bIsValid = true;
	return true;
}

#undef LOCTEXT_NAMESPACE
