// Copyright Dreamrise Studios. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "UMSEValidateDialoguesCommandlet.generated.h"

/**
 * Headless validation of every dialogue in the project.
 *
 *   UnrealEditor-Cmd.exe <Project.uproject> -run=UMSEValidateDialogues
 *
 * Loads each dialogue Blueprint, resolves the branch data through the same
 * reflection path the editor uses, and reports every validation issue. Exits
 * non-zero when any Error-severity issue is found, so it can gate CI.
 *
 * Optional switches:
 *   -Verbose    list each branch, its replies and their resolved targets
 */
UCLASS()
class UMSEDIALOGUEEDITOR_API UUMSEValidateDialoguesCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UUMSEValidateDialoguesCommandlet();

	//~ Begin UCommandlet
	virtual int32 Main(const FString& Params) override;
	//~ End UCommandlet
};
